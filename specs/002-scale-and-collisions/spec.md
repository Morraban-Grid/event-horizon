# 002 - Scale, accuracy and collisions (v0.2)

Status: Implemented (2026-12-13). Measured values and amendments are recorded inline
(A2, A4 to A9, A16, R15, R16).

Builds on [001 - Core N-body simulation](../001-core-nbody/spec.md).

## 1. Summary

Three capabilities that make the simulator usable on realistic systems:

1. **Barnes-Hut** tree gravity, O(N log N), for 10^5 bodies and more.
2. **Higher-order and adaptive integrators**: Yoshida 4th order (fixed step) and
   Hermite 4th order with an adaptive shared time step.
3. **Collisions**: bodies with a radius that merge when they touch.

## 2. Goals and non-goals

Goals: keep the v0.1 guarantees (headless, deterministic, validated against
analytic results), scale to N >= 100,000, and resolve close encounters
accurately.

Non-goals (later specs or never):

- Quadrupole or higher multipole moments (monopole only in v0.2).
- Individual (block) time steps: the adaptive step is shared by all bodies.
- Fragmentation, bouncing or spin: collisions only merge, and merged bodies
  carry no spin.
- Post-Newtonian forces and black holes (spec 003), rendering (spec 004), GPU.
- Bodies are never created, so N only decreases during a run.

## 3. Definitions

- **Opening angle theta**: a tree node of size `s` at distance `d` from a body
  is treated as one point mass when `s / d < theta`.
- **Shared adaptive step**: one time step for the whole system, recomputed
  every step from the current state.
- **Merger**: two bodies with `|r_i - r_j| < radius_i + radius_j` are replaced
  by one body that conserves mass, linear momentum and centre of mass.
- **Lost energy**: total energy removed from the system by merges, tracked so
  that conservation can still be checked (R16).

## 4. Functional requirements

### 4.1 Force models

- R1. A **force model** abstraction (a C++20 concept, no virtual calls in hot
  paths) computes accelerations. Two models exist: `direct` (the v0.1 O(N^2)
  kernel, default) and `barnes_hut`. Integrators take a force model instead of
  raw gravity parameters.
- R2. **Octree.** Built from the current positions every force evaluation
  (reusing its memory), with each node storing total mass, centre of mass and
  size. Leaves hold at most one body. Bodies at identical positions must not
  cause unbounded recursion (a depth limit merges them into one leaf).
- R3. **Barnes-Hut forces** use the monopole approximation with Plummer
  softening identical to `direct`, and the opening criterion of Definition 3.
  `theta = 0` must reproduce the direct sum.
- R4. **Parallelism.** Tree traversal runs in parallel over bodies. The tree
  and the resulting accelerations are **bitwise identical for any thread
  count** (extends spec 001 N1). Tree construction is deterministic and
  parallel for large N (see plan and the A5 measurements for when it pays off).
- R5. `barnes_hut` is selectable from scenarios (`force = "barnes_hut"`,
  `theta = 0.5`). `theta` must be in (0, 2]; `theta = 0` is allowed only in
  tests through the library API.

### 4.2 Integrators and time stepping

- R6. **Yoshida4**: fourth-order symplectic composition of three Leapfrog
  sub-steps with weights `w1 = 1/(2 - 2^(1/3))` and `w0 = -2^(1/3)/(2 - 2^(1/3))`
  (sub-steps `w1 dt`, `w0 dt`, `w1 dt`). Works with both force models.
- R7. **Hermite4**: fourth-order predictor-corrector using accelerations and
  jerks. Requires a jerk-capable force model; only `direct` provides jerk in
  v0.2, so `hermite4` with `barnes_hut` is rejected with a clear error.
- R8. **Adaptive step** (`time_step = "adaptive"`, Hermite4 only): the shared
  step follows the Aarseth criterion with accuracy parameter `eta`
  (default 0.02), never exceeds `dt` (the maximum step), and is clipped so that
  snapshots and the end time are hit exactly.
- R9. Fixed-step mode (`time_step = "fixed"`, default) is unchanged for the
  existing integrators and uses `steps`. Adaptive mode runs to `end_time`
  and ignores `steps` (giving both is an error). Output in adaptive mode is
  scheduled by time with `output_time_interval`.
- R10. Integrator names in scenarios: `leapfrog`, `velocity_verlet`,
  `yoshida4`, `hermite4`.

### 4.3 Collisions

- R11. Bodies have an optional `radius` (default 0 = point mass, never collides,
  not even with a larger body whose radius covers it).
  Collisions are enabled with `collisions = true` in `[simulation]`.
- R12. **Detection** runs after every step: every pair with overlapping radii is
  a collision. With `direct` it checks all pairs (parallel); with `barnes_hut`
  it queries the octree. Detection is parallel and its result must not depend
  on the thread count.
- R13. **Resolution** is serial and deterministic: pairs are processed in
  ascending order of `(smaller id, larger id)`; the survivor is the more
  massive body (tie: smaller id) and keeps its id. The merged body has
  `m = m1 + m2`, position and velocity of the centre of mass, and radius
  `(r1^3 + r2^3)^(1/3)` (volume conserving). A body consumed by an earlier merge
  in the same pass is merged into its new owner when it overlaps it.
- R14. **Stable ids.** Every body has an `id` assigned at load time (0..N-1 in
  file order) that never changes. Removing merged bodies preserves the order of
  the survivors.
- R15. **Close-encounter step limit.** With `direct` force and collisions
  enabled, the step is limited so that no approaching pair can close more than
  `max(gap/4, (r1+r2)/10)` of its distance in one step, where
  `gap = d - r1 - r2`. (Milestone 5 amendment: the original text, "1/4 of the
  gap" alone, was a Zeno paradox: every step would close a quarter of what is
  left, so the bodies would never touch and the step would shrink forever. The
  second term lets contact happen within a few steps, with an interpenetration
  of at most 10% of the sum of radii.) With `barnes_hut` this limiter is
  absent: fast, small bodies can tunnel through each other between steps (a
  documented limitation, mitigated by choosing `dt`). (Milestone 6 amendment: the
  limiter is applied in adaptive runs only; a fixed-step run keeps its `dt` by
  definition, so the limiter would contradict `time_step = "fixed"`.) Detection and resolution
  run after **every** integrator step, not only at output times: the limiter
  prevents skipping the overlap, but only if the overlap is looked at.
- R16. **Energy bookkeeping.** (`lost_energy` is signed: a merge can raise the
  energy, see ADR 0009.) Each merge adds `E_before - E_after` (total
  energy of the whole system, computed exactly) to a cumulative `lost_energy`.
  Diagnostics report `lost_energy`, and the energy drift is computed on
  `E + lost_energy`.

### 4.4 Input, output and diagnostics

- R17. Scenario keys added to `[simulation]`: `force`, `theta`, `time_step`,
  `eta`, `end_time`, `output_time_interval`, `diagnostics_interval`,
  `collisions`; to `[[body]]`: `radius`. Unknown keys and incompatible
  combinations (R5, R7, R9, R11) are rejected with a message naming the key.
- R18. **Diagnostics interval.** `diagnostics_interval` (default 1) sets how
  often diagnostics are computed. They always use the exact O(N^2) potential,
  so for large N the CLI warns when it is 1 and N > 20,000. (Amends spec 001 R6,
  which required a row per step: the default keeps that behaviour.)
- R19. **Binary format v2.** Frames carry their own body count and the ids of
  their bodies, because N changes after merges. The writer produces v2; the
  reader still reads v1 files (spec 001 A7 keeps passing). CSV snapshots use
  the stable `id` in the `id` column. Frames also carry each body's radius.
  `end_time` and `output_time_interval` are rejected in fixed mode, `steps`
  and `output_interval` in adaptive mode, and `theta` without `barnes_hut`.
- R20. New built-in scenarios under `scenarios/`: `plummer-10k` (Barnes-Hut),
  `eccentric-kepler` (adaptive Hermite, e = 0.9) and `cold-collapse` (mergers).

## 5. Non-functional requirements

- N1. **Determinism** (extends spec 001 N1): for the same scenario, `direct`
  and `barnes_hut` accelerations, collision outcomes and merged-body ids are
  bitwise identical for any thread count. Energies may differ across thread
  counts by round-off only.
- N2. **Portability and tooling** unchanged: Linux, Windows, macOS; GCC, Clang,
  MSVC; ASan, UBSan and TSan clean.
- N3. **No per-step allocation** (extends spec 001 N4) in force evaluation,
  tree building, collision detection and the integrators, once buffers have
  warmed up. Merges may shrink buffers but never grow them.
- N4. **Validation:** invalid parameters (`theta`, `eta`, negative radius,
  `radius` without `collisions`, etc.) fail before the run starts.

## 6. Acceptance criteria

Thresholds marked **[calibrate]** are initial targets. The first implementation
milestone that can measure them must confirm or amend them *with the measured
values recorded here* (lesson from spec 001, A4).

### Barnes-Hut

- A1. `theta = 0` reproduces the direct sum with relative error < 1e-12.
- A2. RMS relative acceleration error against `direct`, on a 10,000-body
  uniform cluster (softening 0.05): < 1e-2 at `theta = 0.5` and < 2.5e-3 at
  `theta = 0.3`; the error decreases monotonically for theta in
  {1.0, 0.7, 0.5, 0.3, 0.1}. The error is `sqrt(sum |a - a_direct|^2 / sum
  |a_direct|^2)` (a per-body ratio would blow up near the cluster centre where
  the force is almost zero).
  *Calibrated in milestone 2 (2026-12-13), measured:* theta 1.0: 3.6e-2,
  0.7: 1.3e-2, 0.5: 5.8e-3, 0.3: 1.2e-3, 0.1: 4.3e-5. The initial targets
  (2e-2 and 5e-3) were loose; the new ones keep about 2x margin.
- A3. Bitwise identical accelerations for 1, 2, 4 and 8 threads (R4, N1).
- A4. Single-thread speedup of `barnes_hut` over `direct` at N = 100,000 is at
  least 30x; `barnes_hut` is faster than `direct` for N >= 2,000.
  *Calibrated in milestone 3 (2026-12-13), measured* (theta 0.5, uniform
  cluster, 1 thread): 100,000 bodies: 25.6 s direct vs 0.57 s tree = 44.9x;
  50,000: 28.3x; 20,000: 12.9x; 10,000: 8.0x; 5,000: 5.3x; 2,000: 2.8x;
  1,000: 1.8x; 500: 1.1x (break-even near 500 bodies). Initial target was 20x.
- A5. Strong scaling of the force evaluation (tree build included) at
  N = 100,000: speedup >= 3.0x with 4 threads. Speedups with 8 or more threads
  are recorded when an 8-core machine is available, but are not a criterion
  (lesson from spec 001, A5).
  *Calibrated in milestone 3, measured on 4 hardware threads:* 2 threads 1.93x
  to 2.00x, 4 threads 3.38x to 3.72x across runs (85% to 93% efficiency); 8
  threads (oversubscribed) about 3.0x to 3.7x. Initial target was 2.5x.
  Traversal uses dynamic scheduling in chunks of 32 bodies: the static split
  gave only 3.16x (79%) because bodies in dense regions open far more nodes.
  **Parallel build gain is modest** (memory-bound sort and subtree copy): at
  100,000 bodies 8.5 ms serial vs 6.4 ms with 4 threads, at 1,000,000 bodies
  131 ms vs 109 ms. It is used only above `Octree::kParallelBuildMin` = 32,768
  bodies, the measured break-even; below that threads cost more than they save.
- A6. With `barnes_hut`, forces are not pairwise antisymmetric, so momentum is
  *not* conserved to round-off; instead `|P| / sum(m|v|) < 5e-4` over 1,000 steps
  of a virialized 1,000-body cluster. (Spec 001 A4 applies only to `direct`,
  which stays below 1e-10 in the same test.)
  *Calibrated in milestone 2, measured:* 1.3e-4 (initial target 1e-3).

### Integrators

- A7. Convergence order: halving the step reduces the position error after one
  circular orbit by a factor between 14 and 18 for Yoshida4 and Hermite4
  (fixed step), and between 3.5 and 4.5 for Leapfrog and Velocity Verlet.
  *Measured in milestone 4 (2026-12-13), steps per orbit 100 -> 200:* Yoshida4
  16.01, Hermite4 16.35 (ideal 16).
- A8. At the same step on the A1 circular orbit of spec 001 (100 orbits,
  dt = T / 100), the energy drift of Yoshida4 is lower than that of Velocity
  Verlet. *Measured:* Velocity Verlet 4.2e-8, Yoshida4 2.6e-14 (the latter is
  at round-off level), at three force evaluations per step instead of one.
- A9. Eccentric Kepler orbit (e = 0.9, masses 1 and 0.3, 100 orbits), adaptive
  Hermite4 with `max dt = T/20`:
  - with the default `eta = 0.02` the relative energy error stays below 5e-3
    and with `eta = 0.005` below 2e-4; the error at `eta = 0.005` is at least
    20x smaller than at 0.02 (accuracy is controlled by `eta`);
  - the energy error grows linearly with the number of orbits (Hermite is not
    symplectic), so it exceeds 20x the one-orbit error after 100 orbits;
  - fixed-step Velocity Verlet needs at least 10x more steps to reach the same
    error as `eta = 0.02`.
  *Calibrated in milestone 4, measured:* `eta` 0.02: error 2.7e-3 in 17,576
  steps; 0.01: 4.9e-4 in 24,560; 0.005: 8.6e-5 in 34,573; 0.0025: 1.5e-5 in
  48,594; 0.00125: 2.7e-6 in 68,626. The error falls by about 5.6x each time
  `eta` is halved (it scales as steps^-5) and is about 2.6e-5 per orbit at
  `eta = 0.02`. Velocity Verlet needs 800,000 steps (8,000 per orbit) for the
  same 2.7e-3, i.e. 45x more. The initial target (1e-7 at `eta = 0.02`) was an
  unfounded guess: reaching 1e-7 needs `eta` of about 0.0015.
  **Practical consequence:** use Hermite4 for eccentric orbits and close
  encounters over tens of orbits; for very long runs (thousands of orbits)
  prefer Yoshida4 or Velocity Verlet, whose error stays bounded.
- A10. Adaptive runs hit every requested output time and the end time exactly
  (to round-off) and every step is <= `dt`.
- A11. `hermite4` with `barnes_hut` is rejected with an error naming both.
  *Library level (milestone 4):* the combination does not compile, because
  `Hermite4::step` requires a `JerkForceModel` and `BarnesHutForce` is not one
  (tested with a concept check). The scenario-level error message is part of T28.

### Collisions

- A12. Head-on collision of two bodies: they merge at the first step after
  contact, within one step of the analytic contact time; the merged body's
  velocity equals `(m1 v1 + m2 v2) / (m1 + m2)` to 1e-12 relative, and N goes
  from 2 to 1.
- A13. Every merge conserves total mass and linear momentum to 1e-14 relative,
  and the centre-of-mass position to 1e-14 relative to the system size.
- A14. A three-body simultaneous overlap resolves in the documented order,
  identically on every run and thread count; the survivor and ids match R13.
- A15. `cold-collapse` (1,000 bodies with radii) finishes with bitwise identical
  final states for 1, 2 and 4 threads, and `E + lost_energy` stays within
  2e-3 relative.
  *Calibrated in milestone 7:* the shipped scenario (Yoshida4, dt = 5e-4, 4,000
  steps) merges 993 of 1,000 bodies with a drift of 1.3e-6; the test runs it with a
  4x coarser step to keep the sanitizer jobs fast (993 mergers, drift 6.6e-4).
  The original 1e-4 target was a guess; it is met by the shipped scenario but not at
  the coarser step, and Velocity Verlet at dt = 5e-4 gives 2.3e-3.
- A16. With the close-encounter limiter (R15), two small bodies on a grazing
  fast fly-by that would tunnel with a fixed step still merge.
  *Verified in milestone 5:* relative speed 100, miss distance 0.3 < 0.4 =
  r1 + r2, `dt = 0.01`; fixed-step Velocity Verlet produces 0 merges, the
  limited adaptive stepper produces 1.

### I/O and quality

- A17. Binary v2 round-trips bit for bit, including frames with different
  body counts; v1 files written by v0.1 still read correctly (a v1 fixture is
  committed to the repository).
- A18. All spec 001 acceptance criteria still pass unchanged (A1 to A4, A6 to
  A8 of that spec), with the integrators now taking a force model.
- A19. New tests pass under ASan, UBSan and TSan; the no-allocation tests (N3)
  cover tree build, traversal, collision detection and both new integrators.

## 7. Decisions (approved by the project owner, 2026-12-13)

1. **Monopole only** in v0.2; quadrupole moments are deferred.
2. **Shared adaptive step**; individual block steps are out of scope.
3. **Merge-only collisions**; no elastic bounce.
4. **Binary format v2** is a breaking change; the reader keeps v1 support.

## 8. Open questions

- Should `hermite4` also gain a Barnes-Hut jerk later (spec 003 or beyond)?
- Is a periodic or open boundary ever needed? (Assumed open space.)
