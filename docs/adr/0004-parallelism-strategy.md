# ADR 0004: OpenMP with logical threads

Status: Accepted

## Context
The O(N^2) force loop dominates run time and must scale across cores, while
results stay reproducible (ADR 0002). MSVC only supports OpenMP 2.0, and
Apple's compiler ships without OpenMP.

## Decision
- The outer force loop is a plain `omp parallel for` with a signed index and a
  static schedule. Each acceleration is computed by one thread in a fixed
  summation order, so accelerations are bitwise identical for any thread count.
- Reductions (potential energy) do not use the OpenMP `reduction` clause, whose
  combination order is unspecified. Work is split across *logical* threads
  (`for_each_logical_thread`); each writes its own partial sum and partials are
  added in index order. The result depends only on the requested thread count,
  not on how many OS threads the runtime provides.
- Small systems (< 128 bodies) run serially.
- Without OpenMP the same code runs serially (`EH_ENABLE_OPENMP=OFF` or no
  compiler support).

## Consequences
- Thread-count independence of accelerations is stronger than spec 001 N1
  requires; energies differ across thread counts only by round-off.
- ThreadSanitizer runs use the serial build, because libgomp is not
  instrumented. The OpenMP paths are covered by the bitwise-equality tests.
