# 001 - Implementation plan

## Architecture

```
src/core/     Vec3, Bodies (SoA), units, errors
src/physics/  gravity (forces), integrators (Leapfrog, VelocityVerlet), diagnostics
src/sim/      Simulation driver (step loop, output scheduling)
src/io/       Scenario (TOML) loader, CSV and binary snapshot writers/readers
src/app/      CLI entry point
tests/        Unit and validation tests (Catch2)
benchmarks/   Strong-scaling benchmark (Google Benchmark)
```

Library `eh_core` (static) is linked by the CLI, tests and benchmarks.

## Key design decisions

- **Integrators and forces as concepts** (`ForceModel`, `Integrator`), no
  virtual calls in hot paths. The simulation is a template over both.
- **Force kernel:** O(N^2) loop, parallelized over `i` with
  `#pragma omp parallel for schedule(static)`; each thread writes only its
  own `a_i`, so there are no races and no reductions on accelerations.
- **Diagnostics reductions** use OpenMP `reduction(+:...)`; thread-count
  dependence is bounded by N1.
- **Output** runs on a dedicated `std::jthread` fed by a bounded SPSC queue
  so disk I/O does not stall the physics loop. Snapshots are copied into
  pooled buffers (no per-step allocation, N4).
- **Dependencies** (via CMake FetchContent, pinned versions): toml++, CLI11,
  Catch2, Google Benchmark, spdlog.

## Milestones

1. Core types and unit tests.
2. Gravity kernel (serial) validated on two bodies.
3. Integrators + diagnostics, validated on A1, A2.
4. OpenMP parallelization, thread-count tolerance tests.
5. I/O: scenarios, CSV, binary, async writer.
6. CLI and built-in scenarios, A3 and A4.
7. Benchmarks (A5), sanitizer CI jobs (A6).

## Risks

- Floating-point differences across compilers/platforms may break tight
  tolerances; mitigate with platform-aware tolerances documented in tests.
- MSVC's OpenMP is 2.0 only; avoid newer OpenMP constructs.
