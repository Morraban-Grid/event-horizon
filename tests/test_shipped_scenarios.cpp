// Validation of the scenario files shipped in scenarios/ (spec 001: R10, A3, A4).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include <cstring>

#include "io/binary_snapshot.hpp"
#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"

using Catch::Approx;

namespace {

std::filesystem::path scenario_path(const std::string& name) {
    return std::filesystem::path(EH_SCENARIOS_DIR) / (name + ".toml");
}

}  // namespace

TEST_CASE("Every shipped scenario parses", "[scenarios]") {
    std::size_t found = 0;
    for (const auto& entry : std::filesystem::directory_iterator(EH_SCENARIOS_DIR)) {
        if (entry.path().extension() != ".toml") continue;
        INFO("file: " << entry.path());
        CHECK_NOTHROW(eh::load_scenario(entry.path()));
        ++found;
    }
    CHECK(found >= 10);
}

TEST_CASE("R10: the three built-in scenarios exist", "[scenarios]") {
    for (const char* name : {"two-body-circular", "figure-eight", "random-cluster", "plummer-10k",
                             "eccentric-kepler", "cold-collapse", "perihelion-precession",
                             "black-hole-accretion", "solar-system", "s2-sgr-a"}) {
        INFO(name);
        CHECK(std::filesystem::exists(scenario_path(name)));
    }
}

TEST_CASE("A3: the figure-eight stays periodic over 100 periods", "[scenarios][A3]") {
    eh::Scenario s = eh::load_scenario(scenario_path("figure-eight"));
    REQUIRE(s.bodies.size() == 3);

    constexpr double kPeriod = 6.32591398;
    constexpr int kStepsPerPeriod = 4000;
    constexpr int kPeriods = 100;
    const double dt = kPeriod / kStepsPerPeriod;

    const eh::Bodies initial = s.bodies;
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);
    eh::VelocityVerlet integrator;

    double worst = 0.0;
    for (int period = 1; period <= kPeriods; ++period) {
        for (int i = 0; i < kStepsPerPeriod; ++i) integrator.step(s.bodies, acc, s.gravity, dt);
        double error = 0.0;
        for (std::size_t b = 0; b < 3; ++b) {
            error = std::max(error, eh::norm(s.bodies.position(b) - initial.position(b)));
        }
        worst = std::max(worst, error);
    }

    INFO("worst position error over 100 periods: " << worst);
    CHECK(worst < 1e-3);
}

TEST_CASE("A4: figure-eight conserves momentum and angular momentum", "[scenarios][A4]") {
    eh::Scenario s = eh::load_scenario(scenario_path("figure-eight"));
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);

    const auto start = eh::compute_diagnostics(s.bodies, s.gravity);
    eh::VelocityVerlet integrator;
    for (int i = 0; i < 100000; ++i) integrator.step(s.bodies, acc, s.gravity, s.dt);
    const auto end = eh::compute_diagnostics(s.bodies, s.gravity);

    double momentum_scale = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        momentum_scale += s.bodies.mass(i) * eh::norm(s.bodies.velocity(i));
    }
    CHECK(eh::norm(end.momentum) < 1e-10 * momentum_scale);
    CHECK(eh::norm(end.angular_momentum - start.angular_momentum) <
          1e-10 * eh::norm(start.angular_momentum) + 1e-12);
}

TEST_CASE("A4: random cluster conserves momentum and angular momentum", "[scenarios][A4]") {
    eh::Scenario s = eh::load_scenario(scenario_path("random-cluster"));
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);

    const auto start = eh::compute_diagnostics(s.bodies, s.gravity);
    eh::VelocityVerlet integrator;
    for (std::size_t i = 0; i < s.steps; ++i) integrator.step(s.bodies, acc, s.gravity, s.dt);
    const auto end = eh::compute_diagnostics(s.bodies, s.gravity);

    double momentum_scale = 0.0;
    for (std::size_t i = 0; i < s.bodies.size(); ++i) {
        momentum_scale += s.bodies.mass(i) * eh::norm(s.bodies.velocity(i));
    }
    CHECK(eh::norm(end.momentum) < 1e-10 * momentum_scale);
    CHECK(eh::norm(end.angular_momentum - start.angular_momentum) <
          1e-10 * eh::norm(start.angular_momentum));
}

TEST_CASE("R20: plummer-10k is a Barnes-Hut scenario of 10,000 bodies", "[scenarios][R20]") {
    const eh::Scenario s = eh::load_scenario(scenario_path("plummer-10k"));
    CHECK(s.bodies.size() == 10000);
    CHECK(s.force == eh::ForceKind::BarnesHut);
    CHECK(s.diagnostics_interval > 1);  // otherwise every step pays an O(N^2) potential
    CHECK(eh::diagnostics_cost_warning(s).empty());
}

TEST_CASE("R20: eccentric-kepler runs adaptively and ends exactly at end_time", "[scenarios][R20]") {
    eh::Scenario s = eh::load_scenario(scenario_path("eccentric-kepler"));
    CHECK(s.integrator == eh::IntegratorKind::Hermite4);
    CHECK(s.time_step == eh::TimeStepMode::Adaptive);

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.file("o");
    options.write_csv = false;
    options.write_binary = false;
    const double end_time = s.end_time;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.final_time == end_time);
    CHECK(r.snapshots_written == 21);        // 0 and one per orbit, 20 orbits
    CHECK(r.max_energy_drift < 1e-4);        // measured 1.7e-5 in 6,809 steps
}

TEST_CASE("A15: cold-collapse is bitwise identical for 1, 2 and 4 threads", "[scenarios][A15][N1]") {
    // Run through the collapse (free-fall time about 1.1) and beyond, with a step four
    // times coarser than the scenario's so the sanitizer jobs stay fast.
    auto run = [](int threads) {
        eh::Scenario s = eh::load_scenario(scenario_path("cold-collapse"));
        s.dt *= 4.0;
        s.steps = 650;
        s.output_interval = 650;
        s.diagnostics_interval = 25;
        s.gravity.threads = threads;
        eh::testing::TempDir dir;
        eh::RunOptions options;
        options.output_dir = dir.file("o");
        options.write_csv = false;
        options.write_binary = false;
        return eh::run_simulation(std::move(s), options);
    };

    const auto reference = run(1);
    REQUIRE(reference.merges > 100);  // the scenario really collapses and merges
    // E + lost_energy is conserved between merges to the integrator's accuracy.
    CHECK(reference.max_energy_drift < 1e-3);  // [calibrate]
    WARN("A15 measured: " << reference.merges << " merges, drift " << reference.max_energy_drift);

    for (int threads : {2, 4}) {
        INFO("threads = " << threads);
        const auto r = run(threads);
        REQUIRE(r.final_bodies.size() == reference.final_bodies.size());
        const std::size_t bytes = r.final_bodies.size() * sizeof(double);
        CHECK(std::memcmp(r.final_bodies.px().data(), reference.final_bodies.px().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.py().data(), reference.final_bodies.py().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.pz().data(), reference.final_bodies.pz().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.vx().data(), reference.final_bodies.vx().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.masses().data(), reference.final_bodies.masses().data(), bytes) == 0);
        CHECK(r.final_bodies.ids() == reference.final_bodies.ids());
        CHECK(r.merges == reference.merges);
        CHECK(std::memcmp(&r.lost_energy, &reference.lost_energy, sizeof(double)) == 0);
    }
}

TEST_CASE("R14: perihelion-precession is a 1PN scenario of two bodies", "[scenarios][R14][pn]") {
    eh::Scenario s = eh::load_scenario(scenario_path("perihelion-precession"));
    CHECK(s.integrator == eh::IntegratorKind::PnVerlet);
    REQUIRE(s.speed_of_light.has_value());
    CHECK(*s.speed_of_light == 10.0);
    CHECK(s.bodies.size() == 2);

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.file("o");
    options.write_csv = false;
    options.write_binary = false;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.snapshots_written == 11);  // 0 and one per orbit, 10 orbits
    CHECK(r.max_energy_drift < 5e-2);  // measured 3.1e-2: 1PN truncation at epsilon = 0.01
    CHECK(eh::post_newtonian_validity_warning(r).empty());
}

TEST_CASE("R14: black-hole-accretion swallows stars and the black hole keeps id 0", "[scenarios][R14][pn]") {
    eh::Scenario s = eh::load_scenario(scenario_path("black-hole-accretion"));
    CHECK(s.collisions);
    CHECK(s.bodies.size() == 41);
    CHECK(s.bodies.is_black_hole(0));

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.file("o");
    options.write_csv = false;
    options.write_binary = false;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.merges >= 1);  // measured 7
    CHECK(r.final_bodies.size() == 41 - r.merges);
    CHECK(r.final_bodies.id(0) == 0);
    CHECK(r.final_bodies.is_black_hole(0));
    CHECK(r.final_bodies.mass(0) > 100.0);  // it absorbed at least one star
    CHECK(r.final_bodies.mass(0) <= 100.0 + 0.01 * static_cast<double>(r.merges) + 1e-12);
    CHECK_FALSE(eh::post_newtonian_validity_warning(r).empty());  // infall leaves the 1PN range
}

namespace {

/// Mean orbital period of body `i` in years, from the least-squares slope of the mean
/// longitude of its osculating orbit in Jacobi coordinates (relative to the centre of mass
/// of the bodies before it), which is free of the Sun's reflex motion.
double mean_period(const std::vector<eh::SnapshotFrame>& frames, std::size_t i, double G) {
    const double two_pi = 2.0 * std::acos(-1.0);
    double previous = 0.0, unwrapped = 0.0;
    double n = 0, st = 0, sl = 0, stt = 0, stl = 0;
    for (const eh::SnapshotFrame& f : frames) {
        double inner = 0.0;
        eh::Vec3 centre, centre_velocity;
        for (std::size_t j = 0; j < i; ++j) {
            inner += f.bodies.mass(j);
            centre += f.bodies.mass(j) * f.bodies.position(j);
            centre_velocity += f.bodies.mass(j) * f.bodies.velocity(j);
        }
        const eh::Vec3 r = f.bodies.position(i) - centre / inner;
        const eh::Vec3 v = f.bodies.velocity(i) - centre_velocity / inner;
        const double mu = G * (inner + f.bodies.mass(i));
        const eh::Vec3 h = eh::cross(r, v);
        const eh::Vec3 ev = eh::cross(v, h) / mu - r / eh::norm(r);
        const double e = eh::norm(ev);
        // All planets are close to the ecliptic and prograde: angles in the x-y plane.
        const double peri = std::atan2(ev.y, ev.x);
        const double nu = std::atan2(r.y, r.x) - peri;
        const double E = 2.0 * std::atan2(std::sqrt(1 - e) * std::sin(nu / 2), std::sqrt(1 + e) * std::cos(nu / 2));
        const double longitude = peri + E - e * std::sin(E);
        if (n == 0) unwrapped = longitude;
        else unwrapped += std::remainder(longitude - previous, two_pi);
        previous = longitude;
        n += 1;
        st += f.time;
        sl += unwrapped;
        stt += f.time * f.time;
        stl += f.time * unwrapped;
    }
    return two_pi / ((n * stl - st * sl) / (n * stt - st * st));
}

}  // namespace

TEST_CASE("A18: solar-system keeps Kepler's third law and conserves energy", "[scenarios][A18]") {
    eh::Scenario s = eh::load_scenario(scenario_path("solar-system"));
    CHECK(s.integrator == eh::IntegratorKind::Yoshida4);
    REQUIRE(s.bodies.size() == 9);
    const double G = s.gravity.G;
    const eh::Bodies initial = s.bodies;

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.path();
    options.write_csv = false;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.max_energy_drift < 1e-8);
    WARN("A18 solar-system: max energy drift " << r.max_energy_drift);

    std::vector<eh::SnapshotFrame> frames;
    eh::BinarySnapshotReader reader(dir.file("snapshots.ehs"));
    for (eh::SnapshotFrame f; reader.read_next(f);) frames.push_back(f);
    REQUIRE(frames.size() == 4001);

    // Semi-major axes of the source table (au).
    const double a[] = {0.38709927, 0.72333566, 1.00000261, 1.52371034,
                        5.20288700, 9.53667594, 19.18916464, 30.06992276};
    for (std::size_t i = 1; i <= 8; ++i) {
        double mass = 0.0;  // the Sun and the planets up to this one
        for (std::size_t j = 0; j <= i; ++j) mass += initial.mass(j);
        const double kepler = std::sqrt(std::pow(a[i - 1], 3) / mass);
        const double measured = mean_period(frames, i, G);
        const double error = measured / kepler - 1.0;
        WARN("planet " << i << ": period " << measured << " yr, Kepler " << kepler << " yr, error " << 100 * error << " %");
        CHECK(std::abs(error) < 1e-3);
    }
}

TEST_CASE("A18: s2-sgr-a precesses by the Schwarzschild angle", "[scenarios][A18][pn]") {
    eh::Scenario s = eh::load_scenario(scenario_path("s2-sgr-a"));
    CHECK(s.integrator == eh::IntegratorKind::PnVerlet);
    CHECK(s.collisions);
    REQUIRE(s.bodies.size() == 2);
    REQUIRE(s.bodies.is_black_hole(0));
    const double G = s.gravity.G, c = *s.speed_of_light;
    const double mu = G * (s.bodies.mass(0) + s.bodies.mass(1));
    auto runge_lenz = [mu](const eh::Bodies& b) {
        const eh::Vec3 r = b.position(1) - b.position(0), v = b.velocity(1) - b.velocity(0);
        return eh::cross(v, eh::cross(r, v)) / mu - r / eh::norm(r);
    };
    const eh::Vec3 before = runge_lenz(s.bodies);
    const double e = eh::norm(before);
    const double a = eh::norm(s.bodies.position(1) - s.bodies.position(0)) / (1 + e);
    const double expected = 6 * std::acos(-1.0) * mu / (c * c * a * (1 - e * e));

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.path();
    options.write_csv = false;
    options.write_binary = false;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.merges == 0);
    CHECK(eh::post_newtonian_validity_warning(r).empty());

    const eh::Vec3 after = runge_lenz(r.final_bodies);
    const double turned = std::atan2(before.x * after.y - before.y * after.x,
                                     before.x * after.x + before.y * after.y);
    const double arcmin = 180 * 60 / std::acos(-1.0);
    WARN("A18 s2: " << turned / 10 * arcmin << " arcmin per orbit, formula " << expected * arcmin
                    << ", max 1PN energy drift " << r.max_energy_drift);
    CHECK(expected * arcmin == Approx(12.1).epsilon(0.02));
    CHECK(turned / 10 == Approx(expected).epsilon(0.03));
    CHECK(r.max_energy_drift < 5e-4);
}
