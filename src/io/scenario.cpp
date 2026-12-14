#include "io/scenario.hpp"

#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <sstream>

#include <toml++/toml.hpp>

#include "core/error.hpp"
#include "physics/post_newtonian.hpp"

namespace eh {

std::string_view to_string(IntegratorKind kind) {
    switch (kind) {
        case IntegratorKind::Leapfrog:
            return "leapfrog";
        case IntegratorKind::VelocityVerlet:
            return "velocity_verlet";
        case IntegratorKind::Yoshida4:
            return "yoshida4";
        case IntegratorKind::Hermite4:
            return "hermite4";
        case IntegratorKind::PnVerlet:
            return "pn_verlet";
    }
    return "unknown";
}

std::string_view to_string(ForceKind kind) {
    switch (kind) {
        case ForceKind::Direct:
            return "direct";
        case ForceKind::BarnesHut:
            return "barnes_hut";
    }
    return "unknown";
}

std::string_view to_string(TimeStepMode mode) {
    switch (mode) {
        case TimeStepMode::Fixed:
            return "fixed";
        case TimeStepMode::Adaptive:
            return "adaptive";
    }
    return "unknown";
}

namespace {

/// Builds error messages and reads typed values from TOML tables.
class Reader {
public:
    explicit Reader(const std::string& source) : source_(source) {}

    [[noreturn]] void fail(const std::string& where, const std::string& what) const {
        throw ValidationError(source_ + ": " + where + ": " + what);
    }

    void reject_unknown_keys(const toml::table& table, const std::string& where,
                             std::initializer_list<std::string_view> allowed) const {
        for (const auto& [key, value] : table) {
            bool known = false;
            for (std::string_view a : allowed) known = known || (key.str() == a);
            if (!known) fail(where, "unknown key '" + std::string(key.str()) + "'");
        }
    }

    double number(const toml::table& table, const std::string& where, std::string_view key,
                  const double* default_value) const {
        const toml::node* node = table.get(key);
        const std::string path = where + "." + std::string(key);
        if (!node) {
            if (default_value) return *default_value;
            fail(where, "missing required key '" + std::string(key) + "'");
        }
        if (!node->is_number()) fail(path, "must be a number");
        const double v = node->value<double>().value();
        if (!std::isfinite(v)) fail(path, "must be finite");
        return v;
    }

    std::int64_t integer(const toml::table& table, const std::string& where, std::string_view key,
                         const std::int64_t* default_value) const {
        const toml::node* node = table.get(key);
        const std::string path = where + "." + std::string(key);
        if (!node) {
            if (default_value) return *default_value;
            fail(where, "missing required key '" + std::string(key) + "'");
        }
        if (!node->is_integer()) fail(path, "must be an integer");
        return node->value<std::int64_t>().value();
    }

    /// Reads an optional string and maps it through `choices`; fails naming the key.
    template <class T>
    T choice(const toml::table& table, const std::string& where, std::string_view key, T default_value,
             std::initializer_list<std::pair<std::string_view, T>> choices) const {
        const toml::node* node = table.get(key);
        if (!node) return default_value;
        const std::string path = where + "." + std::string(key);
        const auto text = node->value<std::string>();
        if (!text) fail(path, "must be a string");
        std::string options;
        for (const auto& [name, value] : choices) {
            if (*text == name) return value;
            options += (options.empty() ? "'" : ", '") + std::string(name) + "'";
        }
        fail(path, "unknown " + std::string(key) + " '" + *text + "' (use one of " + options + ")");
    }

    bool boolean(const toml::table& table, const std::string& where, std::string_view key,
                 bool default_value) const {
        const toml::node* node = table.get(key);
        if (!node) return default_value;
        if (!node->is_boolean()) fail(where + "." + std::string(key), "must be true or false");
        return node->value<bool>().value();
    }

    bool has(const toml::table& table, std::string_view key) const { return table.contains(key); }

    Vec3 vec3(const toml::table& table, const std::string& where, std::string_view key,
              const Vec3* default_value) const {
        const toml::node* node = table.get(key);
        const std::string path = where + "." + std::string(key);
        if (!node) {
            if (default_value) return *default_value;
            fail(where, "missing required key '" + std::string(key) + "'");
        }
        const toml::array* arr = node->as_array();
        if (!arr || arr->size() != 3) fail(path, "must be an array of 3 numbers");
        double c[3];
        for (std::size_t i = 0; i < 3; ++i) {
            const toml::node& element = (*arr)[i];
            if (!element.is_number()) fail(path, "must be an array of 3 numbers");
            c[i] = element.value<double>().value();
            if (!std::isfinite(c[i])) fail(path, "components must be finite");
        }
        return {c[0], c[1], c[2]};
    }

private:
    const std::string& source_;
};

}  // namespace

Scenario parse_scenario(std::string_view toml_text, const std::string& source) {
    toml::table root;
    try {
        root = toml::parse(toml_text, source);
    } catch (const toml::parse_error& e) {
        std::ostringstream msg;
        msg << source << ": line " << e.source().begin.line << ": " << e.description();
        throw ValidationError(msg.str());
    }

    const Reader r(source);
    r.reject_unknown_keys(root, "scenario", {"name", "simulation", "body"});

    Scenario s;

    if (const toml::node* name = root.get("name")) {
        const auto value = name->value<std::string>();
        if (!value) r.fail("name", "must be a string");
        s.name = *value;
    }

    // [simulation]
    const toml::table* sim = root.get_as<toml::table>("simulation");
    if (!sim) r.fail("scenario", "missing required table [simulation]");
    r.reject_unknown_keys(*sim, "simulation",
                          {"integrator", "force", "theta", "time_step", "dt", "steps",
                           "output_interval", "eta", "end_time", "output_time_interval",
                           "diagnostics_interval", "collisions", "softening", "G", "threads",
                           "speed_of_light"});

    if (!sim->contains("integrator")) r.fail("simulation", "missing required key 'integrator'");
    s.integrator = r.choice<IntegratorKind>(
        *sim, "simulation", "integrator", IntegratorKind::VelocityVerlet,
        {{"leapfrog", IntegratorKind::Leapfrog},
         {"velocity_verlet", IntegratorKind::VelocityVerlet},
         {"yoshida4", IntegratorKind::Yoshida4},
         {"hermite4", IntegratorKind::Hermite4},
         {"pn_verlet", IntegratorKind::PnVerlet}});
    s.force = r.choice<ForceKind>(*sim, "simulation", "force", ForceKind::Direct,
                                  {{"direct", ForceKind::Direct},
                                   {"barnes_hut", ForceKind::BarnesHut}});
    s.time_step = r.choice<TimeStepMode>(*sim, "simulation", "time_step", TimeStepMode::Fixed,
                                         {{"fixed", TimeStepMode::Fixed},
                                          {"adaptive", TimeStepMode::Adaptive}});

    // Cross-validation of the choices (spec 002 R5, R7, R9): name the keys involved.
    if (s.integrator == IntegratorKind::Hermite4 && s.force == ForceKind::BarnesHut) {
        r.fail("simulation.integrator",
               "'hermite4' cannot be used with force = 'barnes_hut': the Hermite scheme needs "
               "the jerk (time derivative of the acceleration), which only force = 'direct' "
               "provides");
    }
    if (s.time_step == TimeStepMode::Adaptive && s.integrator != IntegratorKind::Hermite4) {
        r.fail("simulation.time_step", "'adaptive' requires integrator = 'hermite4'");
    }
    // Post-Newtonian gravity (spec 003 R1, R4, R6, R7).
    if (r.has(*sim, "speed_of_light")) {
        const double zero_c = 0.0;
        const double c = r.number(*sim, "simulation", "speed_of_light", &zero_c);
        if (!(c > 0.0)) r.fail("simulation.speed_of_light", "must be positive");
        s.speed_of_light = c;
        if (s.integrator != IntegratorKind::PnVerlet) {
            r.fail("simulation.speed_of_light",
                   "post-Newtonian gravity needs integrator = 'pn_verlet' (its force depends on the "
                   "velocities, which '" + std::string(to_string(s.integrator)) +
                       "' does not support)");
        }
        if (s.force != ForceKind::Direct) {
            r.fail("simulation.speed_of_light",
                   "post-Newtonian gravity needs force = 'direct', not '" +
                       std::string(to_string(s.force)) + "'");
        }
    } else if (s.integrator == IntegratorKind::PnVerlet) {
        r.fail("simulation.integrator", "'pn_verlet' needs the key 'speed_of_light'");
    }

    const bool adaptive = s.time_step == TimeStepMode::Adaptive;
    auto only_in = [&](std::string_view key, bool allowed, const char* mode) {
        if (r.has(*sim, key) && !allowed) {
            r.fail("simulation." + std::string(key),
                   std::string("only applies to time_step = '") + mode + "'");
        }
    };
    only_in("steps", !adaptive, "fixed");
    only_in("output_interval", !adaptive, "fixed");
    only_in("eta", adaptive, "adaptive");
    only_in("end_time", adaptive, "adaptive");
    only_in("output_time_interval", adaptive, "adaptive");
    if (r.has(*sim, "theta") && s.force != ForceKind::BarnesHut) {
        r.fail("simulation.theta", "only applies to force = 'barnes_hut'");
    }

    s.dt = r.number(*sim, "simulation", "dt", nullptr);
    if (s.dt <= 0.0) r.fail("simulation.dt", "must be positive");

    const double default_theta = 0.5;
    s.theta = r.number(*sim, "simulation", "theta", &default_theta);
    if (!(s.theta > 0.0 && s.theta <= 2.0)) r.fail("simulation.theta", "must be in (0, 2]");

    const std::int64_t one = 1;
    if (adaptive) {
        const double default_eta = 0.02;
        s.eta = r.number(*sim, "simulation", "eta", &default_eta);
        if (s.eta <= 0.0) r.fail("simulation.eta", "must be positive");
        s.end_time = r.number(*sim, "simulation", "end_time", nullptr);
        if (s.end_time <= 0.0) r.fail("simulation.end_time", "must be positive");
        s.output_time_interval = r.number(*sim, "simulation", "output_time_interval", &s.end_time);
        if (s.output_time_interval <= 0.0) {
            r.fail("simulation.output_time_interval", "must be positive");
        }
    } else {
        const std::int64_t steps = r.integer(*sim, "simulation", "steps", nullptr);
        if (steps <= 0) r.fail("simulation.steps", "must be positive");
        s.steps = static_cast<std::size_t>(steps);

        const std::int64_t interval = r.integer(*sim, "simulation", "output_interval", &one);
        if (interval <= 0) r.fail("simulation.output_interval", "must be positive");
        s.output_interval = static_cast<std::size_t>(interval);
    }

    const std::int64_t diag = r.integer(*sim, "simulation", "diagnostics_interval", &one);
    if (diag <= 0) r.fail("simulation.diagnostics_interval", "must be positive");
    s.diagnostics_interval = static_cast<std::size_t>(diag);

    s.collisions = r.boolean(*sim, "simulation", "collisions", false);

    const double zero = 0.0;
    s.gravity.softening = r.number(*sim, "simulation", "softening", &zero);
    if (s.gravity.softening < 0.0) r.fail("simulation.softening", "must not be negative");

    const double unit = 1.0;
    s.gravity.G = r.number(*sim, "simulation", "G", &unit);
    if (s.gravity.G <= 0.0) r.fail("simulation.G", "must be positive");

    const std::int64_t default_threads = 0;
    const std::int64_t threads = r.integer(*sim, "simulation", "threads", &default_threads);
    if (threads < 0 || threads > std::numeric_limits<int>::max()) {
        r.fail("simulation.threads", "must be between 0 and " +
                                         std::to_string(std::numeric_limits<int>::max()));
    }
    s.gravity.threads = static_cast<int>(threads);

    // [[body]]
    const toml::array* bodies = root.get_as<toml::array>("body");
    if (!bodies || bodies->empty()) r.fail("scenario", "at least one [[body]] is required");
    if (!bodies->is_array_of_tables()) r.fail("body", "must be an array of tables ([[body]])");

    const Vec3 at_rest;
    std::size_t index = 0;
    for (const toml::node& node : *bodies) {
        const toml::table& body = *node.as_table();
        const std::string where = "body[" + std::to_string(index) + "]";
        r.reject_unknown_keys(body, where, {"mass", "position", "velocity", "radius", "black_hole"});

        const double mass = r.number(body, where, "mass", nullptr);
        const Vec3 position = r.vec3(body, where, "position", nullptr);
        const Vec3 velocity = r.vec3(body, where, "velocity", &at_rest);
        double radius = r.number(body, where, "radius", &zero);
        const bool black_hole = r.boolean(body, where, "black_hole", false);
        if (black_hole) {
            if (!s.speed_of_light) {
                r.fail(where + ".black_hole", "needs simulation.speed_of_light (the horizon radius is 2 G M / c^2)");
            }
            if (r.has(body, "radius")) {
                r.fail(where + ".radius", "must not be given for a black hole: it is 2 G M / c^2");
            }
            if (!(mass > 0.0)) r.fail(where + ".mass", "must be positive for a black hole");
            radius = horizon_radius(s.gravity.G, mass, *s.speed_of_light);
        }
        try {
            s.bodies.add(mass, position, velocity, radius,
                         black_hole ? BodyKind::BlackHole : BodyKind::Ordinary);
        } catch (const ValidationError& e) {
            r.fail(where, e.what());
        }
        ++index;
    }
    s.bodies.validate();
    return s;
}

Scenario load_scenario(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in) throw IoError("cannot open scenario file: " + path.string());
    std::ostringstream text;
    text << in.rdbuf();
    if (in.bad()) throw IoError("cannot read scenario file: " + path.string());
    return parse_scenario(text.str(), path.string());
}

}  // namespace eh
