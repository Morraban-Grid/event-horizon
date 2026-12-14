#include "io/cluster.hpp"

#include <cmath>
#include <locale>
#include <sstream>
#include <vector>

#include "core/error.hpp"

namespace eh {

std::string_view to_string(ClusterModel model) {
    switch (model) {
        case ClusterModel::Uniform:
            return "uniform";
        case ClusterModel::Cold:
            return "cold";
        case ClusterModel::Plummer:
            return "plummer";
    }
    return "unknown";
}

namespace {

/// SplitMix64: tiny, fast, well distributed, identical on every platform.
class SplitMix64 {
public:
    explicit SplitMix64(std::uint64_t seed) : state_(seed) {}

    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    /// Uniform in [0, 1).
    double uniform() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }

    /// Approximately standard normal (Irwin-Hall: sum of 12 uniforms minus 6).
    double gaussian() {
        double sum = 0.0;
        for (int i = 0; i < 12; ++i) sum += uniform();
        return sum - 6.0;
    }

private:
    std::uint64_t state_;
};

/// A uniformly distributed unit vector, by rejection inside the unit ball.
Vec3 random_direction(SplitMix64& rng) {
    Vec3 p;
    double n2;
    do {
        p = {2.0 * rng.uniform() - 1.0, 2.0 * rng.uniform() - 1.0, 2.0 * rng.uniform() - 1.0};
        n2 = norm2(p);
    } while (n2 > 1.0 || n2 < 1e-12);
    return p / std::sqrt(n2);
}

}  // namespace

Scenario make_random_cluster(const ClusterOptions& o) {
    if (o.bodies < 2) throw ValidationError("a cluster needs at least 2 bodies");
    if (!std::isfinite(o.dt) || o.dt <= 0.0) throw ValidationError("dt must be positive");
    if (o.steps == 0) throw ValidationError("steps must be positive");
    if (!std::isfinite(o.radius) || o.radius < 0.0) throw ValidationError("radius must not be negative");
    if (!std::isfinite(o.theta) || o.theta <= 0.0 || o.theta > 2.0) {
        throw ValidationError("theta must be in (0, 2]");
    }
    if (o.diagnostics_interval == 0) throw ValidationError("diagnostics_interval must be positive");
    if (o.integrator == IntegratorKind::Hermite4 && o.force == ForceKind::BarnesHut) {
        throw ValidationError("hermite4 cannot be used with barnes_hut");
    }
    if (!std::isfinite(o.softening) || o.softening < 0.0) {
        throw ValidationError("softening must not be negative");
    }

    SplitMix64 rng(o.seed);
    const double mass = 1.0 / static_cast<double>(o.bodies);
    // Uniform sphere of radius R=1 and total mass M=1: U = -3/5 and the virial
    // theorem asks for K = 3/10, i.e. v_rms^2 = 2K/M = 3/5, so sigma^2 = 1/5 per axis.
    const double sigma = std::sqrt(0.2);

    std::vector<Vec3> positions;
    std::vector<Vec3> velocities;
    positions.reserve(o.bodies);
    velocities.reserve(o.bodies);
    for (std::size_t i = 0; i < o.bodies; ++i) {
        if (o.model == ClusterModel::Plummer) {
            // Aarseth, Henon and Wielen (1974): radius from the cumulative mass
            // fraction, speed by rejection from the distribution function.
            double r = 0.0;
            do {
                double x;
                do {
                    x = rng.uniform();
                } while (x <= 0.0);
                r = 1.0 / std::sqrt(std::pow(std::cbrt(x), -2.0) - 1.0);
            } while (!(r < 30.0));  // cut the extreme tail
            double q;
            double g;
            do {
                q = rng.uniform();
                g = rng.uniform() * 0.1;
            } while (g > q * q * std::pow(1.0 - q * q, 3.5));
            const double speed = q * std::sqrt(2.0) * std::pow(1.0 + r * r, -0.25);
            positions.push_back(r * random_direction(rng));
            velocities.push_back(speed * random_direction(rng));
        } else {
            Vec3 p;
            do {  // rejection sampling inside the unit sphere
                p = {2.0 * rng.uniform() - 1.0, 2.0 * rng.uniform() - 1.0, 2.0 * rng.uniform() - 1.0};
            } while (norm2(p) > 1.0);
            positions.push_back(p);
            if (o.model == ClusterModel::Cold) {
                velocities.push_back({});
            } else {
                velocities.push_back(
                    {sigma * rng.gaussian(), sigma * rng.gaussian(), sigma * rng.gaussian()});
            }
        }
    }

    // Move to the centre-of-mass frame (all masses are equal).
    Vec3 mean_position;
    Vec3 mean_velocity;
    for (std::size_t i = 0; i < o.bodies; ++i) {
        mean_position += positions[i];
        mean_velocity += velocities[i];
    }
    mean_position /= static_cast<double>(o.bodies);
    mean_velocity /= static_cast<double>(o.bodies);

    Scenario s;
    s.name = std::string(o.model == ClusterModel::Uniform ? "random-cluster" : to_string(o.model)) +
             "-n" + std::to_string(o.bodies) + "-seed" + std::to_string(o.seed);
    s.integrator = o.integrator;
    s.force = o.force;
    s.theta = o.theta;
    s.diagnostics_interval = o.diagnostics_interval;
    s.collisions = o.collisions;
    s.dt = o.dt;
    s.steps = o.steps;
    s.output_interval = o.steps >= 100 ? o.steps / 100 : 1;
    s.gravity.softening = o.softening;
    s.bodies.reserve(o.bodies);
    for (std::size_t i = 0; i < o.bodies; ++i) {
        s.bodies.add(mass, positions[i] - mean_position, velocities[i] - mean_velocity, o.radius);
    }
    return s;
}

std::string to_toml(const Scenario& s) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(17);

    auto vec = [&](const Vec3& v) { out << '[' << v.x << ", " << v.y << ", " << v.z << ']'; };

    if (!s.name.empty()) {
        out << "name = \"";
        for (char c : s.name) {
            if (c == '"' || c == '\\') out << '\\';
            out << c;
        }
        out << "\"\n\n";
    }
    out << "[simulation]\n"
        << "integrator = \"" << to_string(s.integrator) << "\"\n"
        << "force = \"" << to_string(s.force) << "\"\n";
    if (s.force == ForceKind::BarnesHut) out << "theta = " << s.theta << "\n";
    out << "time_step = \"" << to_string(s.time_step) << "\"\n"
        << "dt = " << s.dt << "\n";
    if (s.time_step == TimeStepMode::Adaptive) {
        out << "eta = " << s.eta << "\n"
            << "end_time = " << s.end_time << "\n"
            << "output_time_interval = " << s.output_time_interval << "\n";
    } else {
        out << "steps = " << s.steps << "\n"
            << "output_interval = " << s.output_interval << "\n";
    }
    if (s.speed_of_light) out << "speed_of_light = " << *s.speed_of_light << "\n";
    out << "diagnostics_interval = " << s.diagnostics_interval << "\n"
        << "collisions = " << (s.collisions ? "true" : "false") << "\n"
        << "softening = " << s.gravity.softening << "\n"
        << "G = " << s.gravity.G << "\n"
        << "threads = " << s.gravity.threads << "\n";

    for (std::size_t i = 0; i < s.bodies.size(); ++i) {
        out << "\n[[body]]\nmass = " << s.bodies.mass(i) << "\nposition = ";
        vec(s.bodies.position(i));
        out << "\nvelocity = ";
        vec(s.bodies.velocity(i));
        if (s.bodies.is_black_hole(i)) {
            out << "\nblack_hole = true";  // the radius is derived from the mass
        } else if (s.bodies.radius(i) > 0.0) {
            out << "\nradius = " << s.bodies.radius(i);
        }
        out << '\n';
    }
    return out.str();
}

}  // namespace eh
