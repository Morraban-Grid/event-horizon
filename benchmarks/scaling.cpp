// Strong-scaling and comparison reports (spec 001 A5, spec 002 A4 and A5).
//
//   eh_scaling [bodies=10000] [repeats=3] [model=direct|barnes_hut|compare]
//
//   direct       strong scaling of the O(N^2) force kernel
//   barnes_hut   strong scaling of the tree force, with the tree build timed
//                separately (theta = 0.5)
//   compare      single-thread direct versus Barnes-Hut for growing N
//                (ignores `bodies`)
//
// Times are the best of `repeats` runs of one force evaluation.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "core/bodies.hpp"
#include "core/parallel.hpp"
#include "io/cluster.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"
#include "spatial/octree.hpp"

namespace {

using Clock = std::chrono::steady_clock;

eh::Bodies make_cluster(std::size_t n) {
    eh::ClusterOptions o;
    o.bodies = n;
    o.seed = 12345;
    return eh::make_random_cluster(o).bodies;
}

eh::GravityParams params_with(int threads) {
    eh::GravityParams p;
    p.softening = 0.05;
    p.threads = threads;
    return p;
}

template <class F>
double best_seconds(int repeats, F&& run) {
    run();  // warm-up
    double best = 1e300;
    for (int r = 0; r < repeats; ++r) {
        const auto start = Clock::now();
        run();
        const std::chrono::duration<double> dt = Clock::now() - start;
        best = std::min(best, dt.count());
    }
    return best;
}

void print_header(bool with_build) {
    std::cout << std::setw(8) << "threads";
    if (with_build) std::cout << std::setw(14) << "build [ms]";
    std::cout << std::setw(14) << "force [ms]" << std::setw(10) << "speedup" << std::setw(12)
              << "efficiency" << '\n';
}

void scaling(const eh::Bodies& bodies, int repeats, bool tree, unsigned hw) {
    print_header(tree);
    double base = 0.0;
    for (unsigned t = 1; t <= 2 * hw; t *= 2) {
        const int threads = static_cast<int>(t);
        eh::Accelerations acc;
        double build = 0.0;
        double force = 0.0;
        if (tree) {
            const eh::BarnesHutForce model(params_with(threads), 0.5);
            force = best_seconds(repeats, [&] { model.compute(bodies, acc); });
            eh::Octree octree;
            build = best_seconds(repeats, [&] { octree.build(bodies, threads); });
        } else {
            const eh::DirectForce model(params_with(threads));
            force = best_seconds(repeats, [&] { model.compute(bodies, acc); });
        }
        if (t == 1) base = force;
        const double speedup = base / force;
        std::cout << std::setw(8) << t;
        if (tree) std::cout << std::setw(14) << std::fixed << std::setprecision(1) << build * 1e3;
        std::cout << std::setw(14) << std::fixed << std::setprecision(1) << force * 1e3
                  << std::setw(10) << std::setprecision(2) << speedup << std::setw(11)
                  << std::setprecision(0) << 100.0 * speedup / t << "%\n";
    }
}

void compare(int repeats) {
    std::cout << std::setw(9) << "bodies" << std::setw(14) << "direct [ms]" << std::setw(14)
              << "tree [ms]" << std::setw(10) << "speedup" << "\n";
    for (std::size_t n : {500u, 1000u, 2000u, 5000u, 10000u, 20000u, 50000u, 100000u}) {
        const eh::Bodies bodies = make_cluster(n);
        eh::Accelerations acc;
        const eh::DirectForce direct(params_with(1));
        const eh::BarnesHutForce tree(params_with(1), 0.5);
        // The O(N^2) reference is slow for large N: fewer repeats there.
        const int direct_repeats = n >= 50000 ? 1 : repeats;
        const double td = best_seconds(direct_repeats, [&] { direct.compute(bodies, acc); });
        const double tt = best_seconds(repeats, [&] { tree.compute(bodies, acc); });
        std::cout << std::setw(9) << n << std::setw(14) << std::fixed << std::setprecision(1)
                  << td * 1e3 << std::setw(14) << tt * 1e3 << std::setw(10)
                  << std::setprecision(1) << td / tt << std::endl;
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::size_t n = argc > 1 ? static_cast<std::size_t>(std::atol(argv[1])) : 10000;
    const int repeats = argc > 2 ? std::atoi(argv[2]) : 3;
    const std::string model = argc > 3 ? argv[3] : "direct";
    if (n < 2 || repeats < 1 || (model != "direct" && model != "barnes_hut" && model != "compare")) {
        std::cerr << "usage: eh_scaling [bodies>=2] [repeats>=1] [direct|barnes_hut|compare]\n";
        return 2;
    }

    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    std::cout << "model: " << model << ", hardware threads: " << hw
              << ", OpenMP: " << (eh::openmp_enabled() ? "yes" : "no") << "\n";
    if (!eh::openmp_enabled()) std::cout << "(built without OpenMP: every row is serial)\n";

    if (model == "compare") {
        std::cout << "single thread, theta = 0.5\n\n";
        compare(repeats);
        return 0;
    }
    std::cout << "bodies: " << n << "\n\n";
    scaling(make_cluster(n), repeats, model == "barnes_hut", hw);
    return 0;
}
