#pragma once

#include <cstddef>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace eh {

/// Systems smaller than this run serially: thread start-up would cost more
/// than the O(N^2) work it saves.
inline constexpr std::size_t kParallelThreshold = 128;

/// True when the library was built with OpenMP support.
bool openmp_enabled();

/// Number of threads OpenMP would use by default (1 without OpenMP).
int max_threads();

/// Number of logical threads used for a problem of `n` bodies.
///
/// `requested` <= 0 means "use the OpenMP default". Returns 1 without OpenMP
/// or for small systems. Throws ValidationError if `requested` is negative.
int effective_threads(int requested, std::size_t n);

/// Runs `fn(t)` once for every logical thread id t in [0, nt).
///
/// The work of logical thread t is independent of how many OS threads OpenMP
/// actually provides, so any per-t partial result is reproducible for a fixed
/// `nt`. Combine partials in index order to get bitwise reproducible
/// reductions. `fn` must not throw.
template <class F>
void for_each_logical_thread(int nt, F&& fn) {
#ifdef _OPENMP
    if (nt > 1) {
#pragma omp parallel num_threads(nt)
        {
            const int team = omp_get_num_threads();
            for (int t = omp_get_thread_num(); t < nt; t += team) fn(t);
        }
        return;
    }
#endif
    for (int t = 0; t < nt; ++t) fn(t);
}

}  // namespace eh
