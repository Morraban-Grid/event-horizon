#include "core/parallel.hpp"

#include "core/error.hpp"

namespace eh {

bool openmp_enabled() {
#ifdef _OPENMP
    return true;
#else
    return false;
#endif
}

int max_threads() {
#ifdef _OPENMP
    return omp_get_max_threads();
#else
    return 1;
#endif
}

int effective_threads(int requested, std::size_t n) {
    if (requested < 0) throw ValidationError("thread count must not be negative");
#ifdef _OPENMP
    if (n < kParallelThreshold) return 1;
    return requested > 0 ? requested : max_threads();
#else
    (void)n;
    return 1;
#endif
}

}  // namespace eh
