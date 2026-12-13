// Micro-benchmarks of the hot kernels. Run with:
//   ./build/bench/benchmarks/eh_bench --benchmark_min_time=0.5s

#include <benchmark/benchmark.h>

#include "core/bodies.hpp"
#include "core/parallel.hpp"
#include "physics/diagnostics.hpp"
#include "physics/gravity.hpp"
#include "physics/integrators.hpp"

namespace {

eh::Bodies make_cluster(std::size_t n) {
    // Deterministic pseudo-random positions (no <random> dependency).
    unsigned long long state = 12345;
    auto next = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) / 9007199254740992.0;
    };
    eh::Bodies b;
    b.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        b.add(1.0 / static_cast<double>(n), {next() * 2 - 1, next() * 2 - 1, next() * 2 - 1},
              {next() - 0.5, next() - 0.5, next() - 0.5});
    }
    return b;
}

eh::GravityParams params_with(int threads) {
    eh::GravityParams p;
    p.softening = 0.05;
    p.threads = threads;
    return p;
}

void report(benchmark::State& state, std::size_t n) {
    const double pairs = static_cast<double>(n) * static_cast<double>(n - 1);
    state.counters["interactions/s"] = benchmark::Counter(
        pairs * static_cast<double>(state.iterations()), benchmark::Counter::kIsRate);
}

void BM_Accelerations(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    const eh::Bodies bodies = make_cluster(n);
    const eh::GravityParams params = params_with(static_cast<int>(state.range(1)));
    eh::Accelerations acc;
    for (auto _ : state) {
        eh::compute_accelerations(bodies, params, acc);
        benchmark::DoNotOptimize(acc.ax.data());
    }
    report(state, n);
}

void BM_Diagnostics(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    const eh::Bodies bodies = make_cluster(n);
    const eh::GravityParams params = params_with(static_cast<int>(state.range(1)));
    for (auto _ : state) {
        benchmark::DoNotOptimize(eh::compute_diagnostics(bodies, params));
    }
    report(state, n / 2);  // the potential sums each pair once
}

void BM_VelocityVerletStep(benchmark::State& state) {
    const auto n = static_cast<std::size_t>(state.range(0));
    eh::Bodies bodies = make_cluster(n);
    const eh::GravityParams params = params_with(static_cast<int>(state.range(1)));
    eh::Accelerations acc;
    eh::compute_accelerations(bodies, params, acc);
    eh::VelocityVerlet integrator;
    for (auto _ : state) integrator.step(bodies, acc, params, 1e-4);
    report(state, n);
}

void thread_args(benchmark::internal::Benchmark* b) {
    for (long n : {1000, 4000}) {
        for (long t : {1, 2, 4, 8}) b->Args({n, t});
    }
}

}  // namespace

BENCHMARK(BM_Accelerations)->Apply(thread_args)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(BM_Diagnostics)->Apply(thread_args)->UseRealTime()->Unit(benchmark::kMillisecond);
BENCHMARK(BM_VelocityVerletStep)->Apply(thread_args)->UseRealTime()->Unit(benchmark::kMillisecond);
