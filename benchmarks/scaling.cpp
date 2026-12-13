// Strong-scaling report for the force kernel (spec 001, acceptance A5).
//
//   eh_scaling [bodies=10000] [repeats=3]
//
// Prints, for 1, 2, 4, 8, ... threads up to twice the hardware concurrency,
// the best wall time of one force evaluation, the speedup against one thread
// and the parallel efficiency.

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

#include "core/bodies.hpp"
#include "core/parallel.hpp"
#include "physics/gravity.hpp"

namespace {

eh::Bodies make_cluster(std::size_t n) {
    unsigned long long state = 12345;
    auto next = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) / 9007199254740992.0;
    };
    eh::Bodies b;
    b.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        b.add(1.0 / static_cast<double>(n), {next() * 2 - 1, next() * 2 - 1, next() * 2 - 1}, {});
    }
    return b;
}

double best_time(const eh::Bodies& bodies, int threads, int repeats) {
    eh::GravityParams params;
    params.softening = 0.05;
    params.threads = threads;
    eh::Accelerations acc;
    eh::compute_accelerations(bodies, params, acc);  // warm-up

    double best = 1e300;
    for (int r = 0; r < repeats; ++r) {
        const auto start = std::chrono::steady_clock::now();
        eh::compute_accelerations(bodies, params, acc);
        const std::chrono::duration<double> dt = std::chrono::steady_clock::now() - start;
        best = std::min(best, dt.count());
    }
    return best;
}

}  // namespace

int main(int argc, char** argv) {
    const std::size_t n = argc > 1 ? static_cast<std::size_t>(std::atol(argv[1])) : 10000;
    const int repeats = argc > 2 ? std::atoi(argv[2]) : 3;
    if (n < 2 || repeats < 1) {
        std::cerr << "usage: eh_scaling [bodies>=2] [repeats>=1]\n";
        return 2;
    }

    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    std::cout << "bodies: " << n << ", hardware threads: " << hw
              << ", OpenMP: " << (eh::openmp_enabled() ? "yes" : "no") << "\n\n";
    if (!eh::openmp_enabled()) std::cout << "(built without OpenMP: every row is serial)\n\n";

    const eh::Bodies bodies = make_cluster(n);
    std::cout << std::setw(8) << "threads" << std::setw(14) << "time [ms]" << std::setw(10)
              << "speedup" << std::setw(12) << "efficiency" << '\n';

    double base = 0.0;
    for (unsigned t = 1; t <= 2 * hw; t *= 2) {
        const double seconds = best_time(bodies, static_cast<int>(t), repeats);
        if (t == 1) base = seconds;
        const double speedup = base / seconds;
        std::cout << std::setw(8) << t << std::setw(14) << std::fixed << std::setprecision(1)
                  << seconds * 1e3 << std::setw(10) << std::setprecision(2) << speedup
                  << std::setw(11) << std::setprecision(0) << 100.0 * speedup / t << "%\n";
    }
    return 0;
}
