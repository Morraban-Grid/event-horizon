# 003 - Implementation plan

## Architecture changes

- `Bodies` gains a `kind` array (ordinary / black hole), carried through merging,
  compaction, snapshots and the CSV.
- `PostNewtonianForce` (new `ForceModel`-like class in `src/physics/post_newtonian.*`)
  computes accelerations that depend on velocities; it satisfies a new concept
  `VelocityForceModel` (`compute(const Bodies&, Accelerations&) const`, where the
  result depends on the velocities in `Bodies`). `DirectForce` is unchanged.
- `PnVerlet` (new, in `src/physics/pn_integrator.*`): second order, implicit velocity
  update.
- `CollisionSystem` learns the black-hole merge rule (linear `r_s` instead of the
  volume-conserving radius).
- `Diagnostics` gains 1PN energy and momentum, `d / r_s` and `v / c`.
- `Scenario` gains `speed_of_light`; `IntegratorKind` gains `PnVerlet`.

## Key design decisions

1. **EIH acceleration.** Evaluated in two passes: first the Newtonian accelerations
   `a_j` (the existing kernel), then the PN correction that uses them. This costs two
   O(N^2) sweeps and keeps the PN part free of any implicit dependence. One thread per
   body, fixed summation order, like the direct kernel.
2. **Implicit velocity step (`pn_verlet`).** Per step:
   `x_{n+1/2} = x_n + v_n dt/2`; solve
   `v_{n+1} = v_n + dt * a(x_{n+1/2}, (v_n + v_{n+1})/2)` by fixed-point iteration
   starting from `v_n` (the force at half-step positions makes the scheme symmetric);
   `x_{n+1} = x_{n+1/2} + v_{n+1} dt/2`. Each iteration is one force evaluation; with
   `v << c` the contraction factor is `O(dt * |da/dv|)`, so 3-4 iterations suffice.
   Iteration limit 20 and relative tolerance 1e-14 on the velocity; failing the limit
   is an error (A8). This is the same family as the implicit midpoint rule for the
   velocity part and is time-symmetric; a numerical order test (A6) confirms it.
3. **1PN conserved quantities.** Derived from the EIH Lagrangian; the energy and
   momentum expressions are checked first by symbolic differentiation (done offline in
   a script kept under `tools/`), then by the numerical conservation test A4. No
   coefficient enters the code before it has passed A4 on a two-body system and on a
   three-body system.
4. **Black-hole merge.** In `CollisionSystem::merge`, if either body is a black hole
   the survivor is a black hole and `radius = 2 G M_total / c^2`. This requires the
   system to know `c`; it is passed in `GravityParams`-adjacent options.
5. **Snapshot v3** appends `uint8 kind[n]` after the ids; the reader branches on
   the version as for v2.
6. **Validity ratio** is computed in the diagnostics pass (O(N * B), B = number of
   black holes), not in the force kernel.

## Milestones

1. **Foundation (T1-T5)**: `speed_of_light`, `Bodies::kind`, scenario keys and
   validation, snapshot v3 and CSV, tests that all of v0.2 still passes (A13-A15).
2. **PN force (T6-T10)**: EIH kernel, Newtonian-limit and two-body-formula tests,
   thread-independence, allocations (A1, A2, A5).
3. **Integrator and conservation (T11-T15)**: `pn_verlet`, order test, convergence of
   the implicit step, 1PN energy/momentum, precession and conservation tests
   (A3, A4, A6, A7, A8).
4. **Black holes (T16-T20)**: horizon radius, accretion rule, diagnostics, CLI warning,
   determinism with accretion (A9-A12).
5. **Scenarios and docs (T21-T24)**: `perihelion-precession`, `black-hole-accretion`,
   README, ADRs 0010-0012, CI coverage, spec amendments with measured values.

## Risks

- **EIH transcription errors.** The N-body formula is long. Mitigation: A2 compares
  with an independent two-body closed form; A4 conservation tests catch mistakes in
  the three-body terms; a mutation check on each term.
- **Fixed-point convergence** near fast encounters. Mitigation: the iteration limit
  is an error, not silent; the validity warning tells the user when `v / c` is large.
- **Unphysical absorption radius.** The horizon is a model, not exact GR; stated in
  the README and ADR so results are not over-read.
- **Measured thresholds may differ from the targets** (A3, A4). Calibrate with
  measured values, as in specs 001 and 002.
