#include "io/scenario.hpp"

#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <sstream>

#include <toml++/toml.hpp>

#include "core/error.hpp"

namespace eh {

std::string_view to_string(IntegratorKind kind) {
    switch (kind) {
        case IntegratorKind::Leapfrog:
            return "leapfrog";
        case IntegratorKind::VelocityVerlet:
            return "velocity_verlet";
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
                          {"integrator", "dt", "steps", "output_interval", "softening", "G",
                           "threads"});

    const toml::node* integrator = sim->get("integrator");
    if (!integrator) r.fail("simulation", "missing required key 'integrator'");
    const auto integrator_name = integrator->value<std::string>();
    if (!integrator_name) r.fail("simulation.integrator", "must be a string");
    if (*integrator_name == "leapfrog") {
        s.integrator = IntegratorKind::Leapfrog;
    } else if (*integrator_name == "velocity_verlet") {
        s.integrator = IntegratorKind::VelocityVerlet;
    } else {
        r.fail("simulation.integrator",
               "unknown integrator '" + *integrator_name + "' (use 'leapfrog' or 'velocity_verlet')");
    }

    s.dt = r.number(*sim, "simulation", "dt", nullptr);
    if (s.dt <= 0.0) r.fail("simulation.dt", "must be positive");

    const std::int64_t steps = r.integer(*sim, "simulation", "steps", nullptr);
    if (steps <= 0) r.fail("simulation.steps", "must be positive");
    s.steps = static_cast<std::size_t>(steps);

    const std::int64_t one = 1;
    const std::int64_t interval = r.integer(*sim, "simulation", "output_interval", &one);
    if (interval <= 0) r.fail("simulation.output_interval", "must be positive");
    s.output_interval = static_cast<std::size_t>(interval);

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
        r.reject_unknown_keys(body, where, {"mass", "position", "velocity"});

        const double mass = r.number(body, where, "mass", nullptr);
        const Vec3 position = r.vec3(body, where, "position", nullptr);
        const Vec3 velocity = r.vec3(body, where, "velocity", &at_rest);
        try {
            s.bodies.add(mass, position, velocity);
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
