// Spec 001, N4: no heap allocation per step in the integration loop and no
// allocation per snapshot in the async writer, once buffers are warmed up.
//
// The global allocation functions are replaced for this test binary so that
// every allocation, from any thread, is counted while a probe is active.

#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>

#include "io/async_writer.hpp"
#include "orbit_helpers.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/diagnostics.hpp"
#include "physics/collisions.hpp"
#include "physics/hermite.hpp"
#include "physics/pn_integrator.hpp"
#include "physics/post_newtonian.hpp"
#include "physics/integrators.hpp"
#include "spatial/octree.hpp"
#include "view/scene.hpp"
#include "view/soft_renderer.hpp"
#include "view/trails.hpp"
#include "random_helpers.hpp"

namespace {

std::atomic<bool> g_counting{false};
std::atomic<long> g_allocations{0};

void* counted_alloc(std::size_t size) {
    if (g_counting.load(std::memory_order_relaxed)) {
        g_allocations.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}

/// Counts allocations made (by any thread) while it is alive.
class AllocationProbe {
public:
    AllocationProbe() {
        g_allocations = 0;
        g_counting = true;
    }
    ~AllocationProbe() { g_counting = false; }
    long count() const { return g_allocations.load(); }
};

}  // namespace

void* operator new(std::size_t size) { return counted_alloc(size); }
void* operator new[](std::size_t size) { return counted_alloc(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

class NullSink : public eh::SnapshotSink {
public:
    void write(const eh::SnapshotFrame&) override {}
    void flush() override {}
};

template <class Integrator>
long allocations_over_steps(int threads) {
    eh::Bodies bodies = eh::testing::make_cluster(300, 3);
    eh::GravityParams params;
    params.softening = 0.05;
    params.threads = threads;

    eh::Accelerations acc;
    eh::compute_accelerations(bodies, params, acc);
    Integrator integrator;
    // Warm-up: first steps may size internal buffers and start worker threads.
    for (int i = 0; i < 3; ++i) {
        integrator.step(bodies, acc, params, 1e-3);
        eh::compute_diagnostics(bodies, params);
    }

    AllocationProbe probe;
    for (int i = 0; i < 50; ++i) {
        integrator.step(bodies, acc, params, 1e-3);
        eh::compute_diagnostics(bodies, params);
    }
    return probe.count();
}

}  // namespace

TEST_CASE("N4: Leapfrog steps do not allocate", "[allocations][N4]") {
    CHECK(allocations_over_steps<eh::Leapfrog>(1) == 0);
    CHECK(allocations_over_steps<eh::Leapfrog>(4) == 0);
}

TEST_CASE("N4: Velocity Verlet steps do not allocate", "[allocations][N4]") {
    CHECK(allocations_over_steps<eh::VelocityVerlet>(1) == 0);
    CHECK(allocations_over_steps<eh::VelocityVerlet>(4) == 0);
}

TEST_CASE("N4: queuing snapshots does not allocate", "[allocations][N4]") {
    const eh::Bodies bodies = eh::testing::make_cluster(500, 1);
    eh::AsyncSnapshotWriter writer(std::make_unique<NullSink>(), bodies.size(), 4);

    for (std::uint64_t i = 0; i < 8; ++i) writer.write(i, 0.0, bodies);  // warm-up

    AllocationProbe probe;
    for (std::uint64_t i = 0; i < 200; ++i) writer.write(i, 0.0, bodies);
    writer.close();
    CHECK(probe.count() == 0);
}

TEST_CASE("N3: Barnes-Hut tree build and traversal do not allocate", "[allocations][N3]") {
    for (int threads : {1, 4}) {
        INFO("threads = " << threads);
        eh::Bodies bodies = eh::testing::make_cluster(400, 5);
        eh::GravityParams params;
        params.softening = 0.05;
        params.threads = threads;
        const eh::BarnesHutForce force(params, 0.5);

        eh::Accelerations acc;
        force.compute(bodies, acc);
        eh::VelocityVerlet integrator;
        for (int i = 0; i < 10; ++i) integrator.step(bodies, acc, force, 1e-3);  // warm-up

        AllocationProbe probe;
        for (int i = 0; i < 50; ++i) integrator.step(bodies, acc, force, 1e-3);
        CHECK(probe.count() == 0);
    }
}

TEST_CASE("N3: the parallel octree build does not allocate", "[allocations][N3]") {
    eh::Bodies bodies = eh::testing::make_cluster(5000, 5);
    eh::Octree tree;
    // min_parallel_bodies = 0 forces the parallel path on this small system.
    for (int i = 0; i < 10; ++i) {
        for (std::size_t b = 0; b < bodies.size(); b += 3) bodies.px()[b] += 1e-4;
        tree.build(bodies, 4, 0);  // warm-up
    }

    AllocationProbe probe;
    for (int i = 0; i < 30; ++i) {
        for (std::size_t b = 0; b < bodies.size(); b += 3) bodies.px()[b] += 1e-4;
        tree.build(bodies, 4, 0);
    }
    CHECK(probe.count() == 0);
}

TEST_CASE("N3: Yoshida4 steps do not allocate", "[allocations][N3]") {
    CHECK(allocations_over_steps<eh::Yoshida4>(1) == 0);
    CHECK(allocations_over_steps<eh::Yoshida4>(4) == 0);
}

TEST_CASE("N3: Hermite4 steps and adaptive advancing do not allocate", "[allocations][N3]") {
    for (int threads : {1, 4}) {
        INFO("threads = " << threads);
        eh::Bodies bodies = eh::testing::make_cluster(300, 3);
        eh::GravityParams params;
        params.softening = 0.1;
        params.threads = threads;
        const eh::DirectForce force(params);

        eh::Accelerations acc;
        eh::Jerks jerk;
        eh::AdaptiveHermite4 stepper(0.02, 0.01);
        stepper.start(bodies, acc, jerk, force);
        double t = 0.0;
        for (int i = 0; i < 5; ++i) stepper.advance_to(t += 0.05, bodies, acc, jerk, force);  // warm-up

        AllocationProbe probe;
        for (int i = 0; i < 20; ++i) stepper.advance_to(t += 0.05, bodies, acc, jerk, force);
        CHECK(probe.count() == 0);
    }
}

TEST_CASE("N3: collision detection, merging and the step limiter reach a steady state without allocating",
          "[allocations][N3][collisions]") {
    for (auto method : {eh::CollisionMethod::Direct, eh::CollisionMethod::Tree}) {
        for (int threads : {1, 4}) {
            INFO("threads = " << threads);
            eh::Bodies bodies = eh::testing::make_cluster(400, 9);
            for (auto& r : bodies.radii()) r = 0.2;
            eh::GravityParams params;
            params.softening = 0.05;
            params.threads = threads;
            eh::CollisionSystem system(method, params);

            system.resolve(bodies);  // warm-up: buffers grow once, here
            system.resolve(bodies);
            (void)eh::collision_step_limit(bodies, threads);

            AllocationProbe probe;
            for (int i = 0; i < 10; ++i) {
                (void)system.resolve(bodies);  // nothing left to merge: pure detection
                (void)eh::collision_step_limit(bodies, threads);
            }
            CHECK(probe.count() == 0);
        }
    }
}

TEST_CASE("N3: the 1PN force kernel does not allocate after warm-up", "[allocations][N3][pn]") {
    for (int threads : {1, 4}) {
        INFO("threads = " << threads);
        eh::Bodies bodies = eh::testing::make_cluster(300, 6);
        eh::GravityParams params;
        params.softening = 0.05;
        params.threads = threads;
        const eh::PostNewtonianForce force(params, 10.0);
        eh::Accelerations acc;
        for (int i = 0; i < 3; ++i) force.compute(bodies, acc);  // warm-up sizes the buffers

        AllocationProbe probe;
        for (int i = 0; i < 20; ++i) force.compute(bodies, acc);
        CHECK(probe.count() == 0);
    }
}

TEST_CASE("N3: pn_verlet steps do not allocate after warm-up", "[allocations][N3][pn]") {
    for (int threads : {1, 4}) {
        INFO("threads = " << threads);
        eh::Bodies bodies = eh::testing::make_cluster(200, 4);
        eh::GravityParams params;
        params.softening = 0.1;
        params.threads = threads;
        const eh::PostNewtonianForce force(params, 50.0);
        eh::PnVerlet integrator;
        for (int i = 0; i < 3; ++i) integrator.step(bodies, force, 1e-3);

        AllocationProbe probe;
        for (int i = 0; i < 20; ++i) integrator.step(bodies, force, 1e-3);
        CHECK(probe.count() == 0);
    }
}

TEST_CASE("N4 probe control: the probe does detect allocations", "[allocations][N4]") {
    AllocationProbe probe;
    // Call the allocation function directly and touch the memory: a plain
    // `new int[16]; delete[]` pair may legally be elided by the compiler.
    void* volatile block = ::operator new(16);
    *static_cast<volatile char*>(block) = 1;
    ::operator delete(block);
    CHECK(probe.count() >= 1);
}

TEST_CASE("N3: black-hole accretion merges do not allocate after warm-up",
          "[allocations][N3][pn][collisions]") {
    for (auto method : {eh::CollisionMethod::Direct, eh::CollisionMethod::Tree}) {
        eh::Bodies proto = eh::testing::make_cluster(300, 12);
        for (auto& r : proto.radii()) r = 0.15;
        proto.add(50.0, {0, 0, 0}, {0, 0, 0}, 0.4, eh::BodyKind::BlackHole);
        eh::GravityParams params;
        params.softening = 0.05;
        params.threads = 1;
        eh::CollisionSystem system(method, params, 10.0);

        eh::Bodies warm = proto;
        eh::Bodies measured = proto;
        CHECK(system.resolve(warm).merges > 0);  // warm-up sizes the buffers

        AllocationProbe probe;
        const auto report = system.resolve(measured);
        CHECK(probe.count() == 0);
        CHECK(report.merges > 0);
    }
}

TEST_CASE("N3: scene construction, trails and the software renderer do not allocate after warm-up",
          "[allocations][N3][view]") {
    for (int threads : {1, 4}) {
        INFO("threads = " << threads);
        eh::Bodies bodies = eh::testing::make_cluster(500, 8);
        bodies.add(100.0, {0, 0, 0}, {}, 0.3, eh::BodyKind::BlackHole);
        eh::view::Camera camera;
        camera.distance = 6.0;
        eh::view::SceneOptions options;
        options.width = 320;
        options.height = 180;
        eh::view::Scene scene;
        eh::view::TrailStore trails(20);
        eh::view::SoftRenderer renderer;
        eh::view::Image image;

        auto frame = [&] {
            for (std::size_t i = 0; i < bodies.size(); ++i) {  // move a little so trails differ
                bodies.set_position(i, bodies.position(i) + eh::Vec3{0.001, 0.002, 0.0});
            }
            trails.update(bodies);
            eh::view::build_scene(bodies, camera, options, scene);
            eh::view::build_trails(trails, camera, options, scene);
            renderer.render(scene, image, threads);
        };
        for (int i = 0; i < 25; ++i) frame();  // warm-up fills the ring buffers and sizes everything

        AllocationProbe probe;
        for (int i = 0; i < 10; ++i) frame();
        CHECK(probe.count() == 0);
    }
}
