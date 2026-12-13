# 001 - Core N-body simulation (v0.1)

Status: Implemented (v0.1)

## 1. Summary

A headless C++20 library (`eh_core`) and a CLI (`event-horizon`) that advance a
set of gravitating point bodies in time and write their state to disk. This is
the foundation for every later spec (Barnes-Hut, post-Newtonian black holes,
rendering).

## 2. Goals and non-goals

Goals: correctness validated against analytic solutions, a clean extensible
architecture, and a parallel force computation that scales.

Non-goals (later specs): rendering, relativistic effects, collisions,
Barnes-Hut, adaptive time steps, GPU.

## 3. Definitions

- **Body**: a point mass with position and velocity in 3D.
- **Step**: one integrator advance by a fixed `dt`.
- **Snapshot**: the full state of all bodies at one instant.
- **Natural units**: G = 1; length, mass and time scales are defined by the
  scenario (see R9).

## 4. Functional requirements

- R1. **Body storage.** Mass, position and velocity as `double`, stored as
  Structure of Arrays (separate contiguous arrays per component).
- R2. **Gravity.** Newtonian pairwise acceleration with a Plummer softening
  length `eps >= 0`: `a_i = G * sum_j m_j (r_j - r_i) / (|r_j - r_i|^2 + eps^2)^(3/2)`.
- R3. **Integrators.** Leapfrog (kick-drift-kick) and Velocity Verlet,
  selected by name in the configuration. Both must be second-order and symplectic.
- R4. **Parallel forces.** The pairwise loop is parallelized with OpenMP and
  must also build and run correctly with OpenMP disabled (serial fallback).
- R5. **Snapshot output.** CSV (human readable) and a compact little-endian
  binary format with a versioned header. Written every `output_interval` steps.
- R6. **Diagnostics.** Per step: kinetic energy, potential energy, total energy,
  linear momentum, angular momentum, and the relative energy drift vs. step 0.
- R7. **Scenario input.** A TOML file defines bodies, integrator, `dt`, step
  count, softening, output interval and thread count.
- R8. **CLI.** `event-horizon run <scenario.toml> [--threads N] [--out DIR]
  [--format csv|binary|both]` and `event-horizon --version`. Non-zero exit code
  and a clear message on invalid input. `event-horizon generate-cluster
  [--bodies N] [--seed S] [--dt X] [--steps N] [--softening X] [--out FILE]`
  writes a seeded random cluster as a scenario file (added in milestone 6).
- R9. **Units.** The core works in natural units (G = 1). Scenarios may declare
  a unit system for documentation; conversion helpers live in `core/units`.
- R10. **Built-in scenarios** under `scenarios/`: `two-body-circular`,
  `figure-eight`, and `random-cluster` (seeded, N configurable through
  `generate-cluster`; the shipped file has 200 bodies, seed 42).

## 5. Non-functional requirements

- N1. **Determinism.** For a fixed thread count and seed the result is
  bitwise reproducible. Across different thread counts, results must agree
  within a documented relative tolerance (`1e-12` per step for N <= 1000).
  Rationale: parallel reductions change summation order.
- N2. **Portability.** Builds with GCC 11+, Clang 14+ and MSVC 19.30+ on Linux,
  Windows and macOS.
- N3. **Thread safety.** No data races; the test suite passes under TSan on
  Linux and macOS (Clang/GCC).
- N4. **Memory.** No per-step heap allocation in the integration loop.
- N5. **Validation.** Invalid input (negative mass, NaN, zero bodies, `dt <= 0`)
  is rejected with an explicit error before the simulation starts.

## 6. Acceptance criteria

- A1. Two-body circular orbit (mass ratio 1:1000): relative energy drift
  < 1e-6 after 1000 orbits with `dt = T/1000`.
- A2. Two-body orbit period matches Kepler's third law within 1e-4.
- A3. Chenciner-Montgomery figure-eight stays periodic: position error
  < 1e-3 after 100 periods.
- A4. For a zero-momentum start, total linear momentum stays below 1e-10
  relative to the momentum scale `sum(m_i |v_i|)`, and angular momentum drift
  is < 1e-10 relative, over runs of up to 1e6 steps. (Amended after milestone 3:
  the original absolute bound of 1e-12 ignored system scale; measured drift
  after 1e6 steps was ~2.7e-12 absolute, i.e. floating-point round-off.)
- A5. Performance: N = 10,000 bodies, speedup >= 5x with 8 threads vs. 1 thread
  on an 8+ core machine (recorded by the benchmark, not a hard CI gate).
  Measured so far on a 4-thread machine: 1.96x with 2 threads and 3.81x with 4
  threads (95% efficiency). The 8-thread target has **not been verified** yet
  because no 8-core machine was available; run `eh_scaling 10000` on one.
- A6. The unit tests pass under ASan, UBSan and TSan.
- A7. Binary snapshots round-trip: write then read yields identical data.
- A8. Every invalid-input case in N5 has a test asserting the error.

## 7. Resolved decisions

- Reproducibility is **per thread count** (bitwise) and **tolerance-based
  across thread counts** (see N1). Recorded in ADR 0002.
- Natural units internally, G = 1 (ADR 0003).

## 8. Open questions

- Should the binary format store `float` positions optionally to save space?
  (Default: no, `double` only, for v0.1.)
