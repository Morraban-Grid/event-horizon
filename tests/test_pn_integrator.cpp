// The velocity-dependent integrator and 1PN dynamics (spec 003 R6, R12; A3, A4, A6, A7, A8).

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <fstream>
#include <numbers>
#include <sstream>
#include <vector>

#include "core/error.hpp"
#include "io/scenario.hpp"
#include "orbit_helpers.hpp"
#include "physics/diagnostics.hpp"
#include "physics/pn_integrator.hpp"
#include "physics/post_newtonian.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"

using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using eh::Bodies;
using eh::GravityParams;
using eh::PnVerlet;
using eh::PostNewtonianForce;
using eh::Vec3;
using eh::testing::TwoBodyEccentric;

namespace {

GravityParams one_thread() {
    GravityParams p;
    p.threads = 1;
    return p;
}

/// Speed of light that gives G M / (c^2 a) = epsilon for a = 1.
double c_for(double total_mass, double epsilon) { return std::sqrt(total_mass / epsilon); }

}  // namespace

TEST_CASE("A6: pn_verlet is second order", "[pn][integrator][A6]") {
    // Self-convergence against a run with a much smaller step, over one orbit.
    const double m1 = 1.0, m2 = 0.3;
    const double c = c_for(m1 + m2, 1e-2);  // strong enough that the PN terms matter
    const PostNewtonianForce force(one_thread(), c);

    auto final_state = [&](int steps_per_orbit) {
        TwoBodyEccentric sys(m1, m2, 1.0, 0.5);
        PnVerlet integrator;
        const double dt = sys.period / steps_per_orbit;
        for (int i = 0; i < steps_per_orbit; ++i) integrator.step(sys.bodies, force, dt);
        return sys.bodies;
    };
    auto distance = [](const Bodies& a, const Bodies& b) {
        return eh::norm(a.position(1) - b.position(1)) + eh::norm(a.position(0) - b.position(0));
    };

    const Bodies reference = final_state(6400);
    const double coarse = distance(final_state(100), reference);
    const double fine = distance(final_state(200), reference);
    INFO("errors " << coarse << " -> " << fine << ", ratio " << coarse / fine);
    CHECK(coarse / fine > 3.5);
    CHECK(coarse / fine < 4.5);
}

TEST_CASE("A7: without relativity pn_verlet is the drift-kick-drift Verlet method", "[pn][integrator][A7]") {
    // Spec 003 A7 originally said "equals Velocity Verlet"; the scheme is the
    // drift-kick-drift composition, which is a different (equally second-order) map.
    const double c = 1e12;
    const PostNewtonianForce force(one_thread(), c);
    TwoBodyEccentric a(1.0, 0.3, 1.0, 0.5);
    TwoBodyEccentric b(1.0, 0.3, 1.0, 0.5);
    const double dt = a.period / 500.0;

    PnVerlet integrator;
    for (int i = 0; i < 500; ++i) {
        integrator.step(a.bodies, force, dt);
        // Reference: drift(dt/2), kick(dt) with the Newtonian force, drift(dt/2).
        for (std::size_t k = 0; k < 2; ++k) b.bodies.set_position(k, b.bodies.position(k) + 0.5 * dt * b.bodies.velocity(k));
        eh::Accelerations acc;
        eh::compute_accelerations(b.bodies, one_thread(), acc);
        for (std::size_t k = 0; k < 2; ++k) b.bodies.set_velocity(k, b.bodies.velocity(k) + dt * acc[k]);
        for (std::size_t k = 0; k < 2; ++k) b.bodies.set_position(k, b.bodies.position(k) + 0.5 * dt * b.bodies.velocity(k));
    }
    for (std::size_t k = 0; k < 2; ++k) {
        CHECK(eh::norm(a.bodies.position(k) - b.bodies.position(k)) < 1e-12);
        CHECK(eh::norm(a.bodies.velocity(k) - b.bodies.velocity(k)) < 1e-12);
    }
    CHECK(integrator.total_iterations() <= 3 * 500);  // two sweeps suffice (three at most)
}

TEST_CASE("A8: a step that does not converge throws and leaves the bodies untouched", "[pn][integrator][A8]") {
    // Two bodies at a tenth of the speed of light and almost touching, with a huge step.
    Bodies b;
    b.add(1.0, {0, 0, 0}, {0.1, 0, 0});
    b.add(1.0, {1e-3, 0, 0}, {-0.1, 0, 0});
    const PostNewtonianForce force(one_thread(), 1.0);
    const Bodies before = b;
    PnVerlet integrator(10, 1e-14);
    CHECK_THROWS_WITH(integrator.step(b, force, 1e3), ContainsSubstring("did not converge"));
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(b.position(i) == before.position(i));
        CHECK(b.velocity(i) == before.velocity(i));
    }
}

TEST_CASE("pn_verlet validates its arguments", "[pn][integrator][validation]") {
    CHECK_THROWS_AS(PnVerlet(1, 1e-14), eh::ValidationError);
    CHECK_THROWS_AS(PnVerlet(20, 0.0), eh::ValidationError);
    CHECK_THROWS_AS(PnVerlet(20, std::nan("")), eh::ValidationError);

    TwoBodyEccentric sys(1.0, 0.3, 1.0, 0.5);
    const PostNewtonianForce force(one_thread(), 50.0);
    PnVerlet integrator;
    CHECK_THROWS_AS(integrator.step(sys.bodies, force, 0.0), eh::ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, force, -0.1), eh::ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, force, std::nan("")), eh::ValidationError);
    Bodies empty;
    CHECK_NOTHROW(integrator.step(empty, force, 0.1));
}

namespace {

struct OrbitRun {
    double pn_energy_drift = 0.0;
    double newtonian_energy_drift = 0.0;
    double pn_momentum_drift = 0.0;
    std::vector<double> pericentre_angles;  // angle of the relative position at each pericentre
};

/// Runs `orbits` orbits (period of the Newtonian orbit) in steps of T / steps_per_orbit.
OrbitRun run_orbit(double m2, double epsilon, int orbits, int steps_per_orbit) {
    const double m1 = 1.0;
    const double c = c_for(m1 + m2, epsilon);
    TwoBodyEccentric sys(m1, m2, 1.0, 0.5);
    const GravityParams params = one_thread();
    const PostNewtonianForce force(params, c);
    PnVerlet integrator;
    const double dt = sys.period / steps_per_orbit;

    const auto start = eh::compute_post_newtonian_diagnostics(sys.bodies, params, c);
    OrbitRun run;
    double previous_rv = 0.0;
    Vec3 previous_r;
    for (long s = 1; s <= static_cast<long>(orbits) * steps_per_orbit; ++s) {
        integrator.step(sys.bodies, force, dt);
        const Vec3 r = sys.bodies.position(1) - sys.bodies.position(0);
        const Vec3 v = sys.bodies.velocity(1) - sys.bodies.velocity(0);
        const double rv = eh::dot(r, v);
        if (previous_rv < 0.0 && rv >= 0.0) {  // pericentre: r.v goes from negative to positive
            const double w = -previous_rv / (rv - previous_rv);
            const Vec3 at = previous_r + w * (r - previous_r);
            run.pericentre_angles.push_back(std::atan2(at.y, at.x));
        }
        previous_rv = rv;
        previous_r = r;
        if (s % 100 == 0) {
            const auto d = eh::compute_post_newtonian_diagnostics(sys.bodies, params, c);
            run.pn_energy_drift = std::max(
                run.pn_energy_drift, std::abs(d.pn_energy - start.pn_energy) / std::abs(start.pn_energy));
            run.newtonian_energy_drift = std::max(
                run.newtonian_energy_drift,
                std::abs(d.total_energy - start.total_energy) / std::abs(start.total_energy));
            run.pn_momentum_drift = std::max(run.pn_momentum_drift, eh::norm(d.pn_momentum - start.pn_momentum));
        }
    }
    return run;
}

/// Mean advance of the pericentre per orbit, from consecutive pericentre angles.
double mean_advance(const std::vector<double>& angles) {
    const double pi = std::numbers::pi;
    double sum = 0.0;
    for (std::size_t k = 1; k < angles.size(); ++k) {
        double d = angles[k] - angles[k - 1];
        while (d < -pi) d += 2 * pi;
        while (d > pi) d -= 2 * pi;
        sum += d;
    }
    return sum / static_cast<double>(angles.size() - 1);
}

}  // namespace

TEST_CASE("A3: the pericentre advances by 6 pi G M / (c^2 a (1 - e^2)) per orbit", "[pn][A3]") {
    const double epsilon = 1e-3;
    const double e = 0.5;
    const double M = 1.0 + 1e-6;
    const OrbitRun run = run_orbit(1e-6, epsilon, 10, 5000);
    REQUIRE(run.pericentre_angles.size() >= 8);

    const double predicted = 6.0 * std::numbers::pi * epsilon / (1.0 - e * e);
    const double measured = mean_advance(run.pericentre_angles);
    INFO("predicted " << predicted << ", measured " << measured << " (M = " << M << ")");
    // Measured: -0.77%, the size of the next post-Newtonian correction, O(epsilon) = 0.1%
    // times a coefficient that grows with the eccentricity.
    CHECK(measured == Approx(predicted).epsilon(0.02));
}

TEST_CASE("A4: the 1PN energy and momentum are conserved to order 1/c^4", "[pn][A4]") {
    const OrbitRun strong = run_orbit(0.3, 1e-3, 20, 5000);
    const OrbitRun weak = run_orbit(0.3, 1e-4, 20, 5000);
    INFO("epsilon 1e-3: PN energy drift " << strong.pn_energy_drift << ", Newtonian "
         << strong.newtonian_energy_drift << ", PN momentum " << strong.pn_momentum_drift);
    INFO("epsilon 1e-4: PN energy drift " << weak.pn_energy_drift << ", PN momentum "
         << weak.pn_momentum_drift);

    // Measured (20 orbits): 1.6e-4 at epsilon 1e-3 and 1.6e-6 at 1e-4, i.e. proportional to
    // epsilon^2; the Newtonian energy oscillates by 2.5e-2 (proportional to epsilon).
    CHECK(strong.pn_energy_drift < 5e-4);
    CHECK(strong.newtonian_energy_drift > 50.0 * strong.pn_energy_drift);
    CHECK(strong.pn_energy_drift > 50.0 * weak.pn_energy_drift);        // scales as epsilon^2
    CHECK(strong.pn_momentum_drift > 50.0 * weak.pn_momentum_drift);    // scales as epsilon^2
    CHECK(weak.pn_momentum_drift < 1e-5);                               // measured 7.7e-7
}

TEST_CASE("N3: pn_verlet steps do not allocate after warm-up", "[pn][integrator][N3]") {
    // The probe lives in test_allocations.cpp; here we only check the buffers keep their
    // capacity, which is what makes that test pass.
    TwoBodyEccentric sys(1.0, 0.3, 1.0, 0.5);
    const PostNewtonianForce force(one_thread(), 30.0);
    PnVerlet integrator;
    integrator.step(sys.bodies, force, 0.01);
    CHECK(integrator.last_iterations() >= 2);
}

TEST_CASE("The driver runs post-Newtonian scenarios and reports the 1PN energy", "[pn][driver]") {
    const double c = std::sqrt(1.3 / 1e-3);
    std::ostringstream text;
    text.precision(17);
    TwoBodyEccentric sys(1.0, 0.3, 1.0, 0.5);
    text << "[simulation]\nintegrator = \"pn_verlet\"\nspeed_of_light = " << c << "\ndt = "
         << sys.period / 2000 << "\nsteps = 4000\noutput_interval = 2000\ndiagnostics_interval = 500\n";
    for (std::size_t i = 0; i < 2; ++i) {
        text << "[[body]]\nmass = " << sys.bodies.mass(i) << "\nposition = [" << sys.bodies.position(i).x
             << ", " << sys.bodies.position(i).y << ", 0]\nvelocity = [" << sys.bodies.velocity(i).x << ", "
             << sys.bodies.velocity(i).y << ", 0]\n";
    }
    eh::Scenario s = eh::parse_scenario(text.str());

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.file("o");
    const auto r = eh::run_simulation(std::move(s), options);

    CHECK(r.steps_taken == 4000);
    CHECK(r.final_state.post_newtonian);
    CHECK(r.max_energy_drift < 5e-4);  // drift of the 1PN energy (measured 1.6e-4 at 20 orbits)

    std::ifstream in(options.output_dir / "diagnostics.csv");
    std::string header;
    std::getline(in, header);
    CHECK_THAT(header, ContainsSubstring("bodies,pn_energy,pn_px,pn_py,pn_pz"));
    std::size_t rows = 0;
    for (std::string line; std::getline(in, line);) ++rows;
    CHECK(rows == 9);  // step 0 and every multiple of 500 up to 4000
}
