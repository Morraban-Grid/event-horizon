# 003 - Post-Newtonian gravity and black holes (v0.3)

Status: Implemented (v0.3, milestones 1-5). Approved 2026-12-13. The recommendations of section 7 were accepted: 1PN only,
direct force only, absorbing horizon at `r_s`, new `pn_verlet` integrator.

Builds on [001](../001-core-nbody/spec.md) and [002](../002-scale-and-collisions/spec.md).

## 1. Summary

Event Horizon so far is Newtonian. This spec adds the first relativistic
corrections and the object that motivates them:

1. **Post-Newtonian gravity at first order (1PN)**: the Einstein-Infeld-Hoffmann
   (EIH) equations of motion for N bodies, which reproduce the perihelion
   precession of an orbit and reduce exactly to Newtonian gravity as the speed of
   light goes to infinity.
2. **Black holes**: bodies with a Schwarzschild radius `r_s = 2 G M / c^2` that
   acts as an absorbing event horizon (accretion).
3. **A velocity-dependent integrator**: the 1PN force depends on velocities, so
   Velocity Verlet and Yoshida4 lose their meaning. A second-order integrator with
   an implicit velocity update is added.

## 2. Goals and non-goals

Goals:
- Correct 1PN dynamics, checked against analytic results (perihelion precession,
  the Newtonian limit, conserved 1PN energy and momentum).
- Black holes that swallow what crosses their horizon, conserving mass and momentum.
- Honest limits: the program tells the user when a run leaves the regime where 1PN is
  valid.
- Everything v0.1 and v0.2 does keeps working unchanged (`speed_of_light` absent
  means Newtonian).

Non-goals (deferred, each its own future spec):
- Gravitational-wave radiation reaction (2.5PN), and therefore inspiral and merger of
  black-hole binaries.
- Spin and frame dragging (Kerr, spin-orbit terms), tidal disruption, Hawking radiation.
- Exact general relativity (geodesics in Schwarzschild or Kerr, ray tracing).
- PN forces with Barnes-Hut, and PN with the adaptive Hermite integrator.
- 2PN and higher conservative terms.

## 3. Definitions

- **c**: the speed of light in the simulation's units. With `G = 1` it is a free
  scale parameter: the smaller `c`, the stronger the relativistic effects. The ratio
  that matters is `epsilon = G M / (c^2 r)`.
- **1PN**: terms of relative order `1/c^2` in the equations of motion.
- **Harmonic coordinates**: the coordinate system of the EIH equations. Distances
  in this spec are harmonic-coordinate distances; they differ from Schwarzschild
  coordinates by `G M / c^2`.
- **Black hole**: a body flagged `black_hole = true`. Its collision radius is `r_s`.
- **Validity ratio**: `d / r_s` for the closest pair that involves a black hole.

## 4. Functional requirements

### 4.1 Post-Newtonian force

- R1. New scenario key `[simulation] speed_of_light = c` (finite, positive).
  Absent: Newtonian gravity exactly as in v0.2. Present: 1PN gravity (R2).
- R2. **EIH equations.** With `speed_of_light` set, the acceleration of every body
  is the Newtonian one plus the standard N-body EIH 1PN correction (Will; Blanchet,
  Living Reviews in Relativity, section 7), including the velocity-dependent terms,
  the three-body potential terms and the terms that involve the accelerations of the
  other bodies. The acceleration terms are resolved with the Newtonian accelerations
  (error of order `1/c^4`, consistent with 1PN).
- R3. Softening applies to the Newtonian part only; PN terms use the same softened
  separation so both stay finite. `c -> infinity` recovers the Newtonian result.
- R4. PN is available only with `force = "direct"` and only with the PN integrator
  (R6). Other combinations are rejected at load time with a message naming the keys.
- R5. The PN acceleration kernel is parallel, deterministic (bitwise identical for
  any thread count, as in spec 002 N1) and allocation-free after warm-up.

### 4.2 Integrator

- R6. New integrator `pn_verlet`: second order, velocity update solved implicitly
  by fixed-point iteration (kick with the force evaluated at the average velocity),
  with a documented iteration limit and tolerance. For `c -> infinity` it reduces to
  Velocity Verlet. Fixed step only. If the iteration does not converge within the
  limit the run stops with an error (it never continues with an unconverged step).
- R7. Existing integrators with `speed_of_light` set are rejected (they assume
  forces that do not depend on velocity): the message names the integrator and the key.

### 4.3 Black holes

- R8. `[[body]] black_hole = true` marks a black hole. It requires `speed_of_light`
  and a positive mass. Its `radius` is derived as `r_s = 2 G M / c^2`; giving both
  `radius` and `black_hole` is an error.
- R9. **Accretion** reuses the collision machinery of spec 002 (it requires
  `collisions = true`): a body whose separation from a black hole is smaller than
  `r_s + radius` is absorbed. The result is a black hole with the summed mass,
  centre-of-mass position and velocity, and radius recomputed as `2 G M_total / c^2`
  (linear in mass, unlike the volume-conserving radius of ordinary bodies). Two
  black holes that overlap merge the same way. Energy and ledger rules of spec 002
  R16 apply.
- R10. A black hole keeps its id when it survives (R13 of spec 002); an ordinary body
  absorbed by it disappears from later snapshots.
- R11. **Validity warnings.** Diagnostics report, per row, the smallest ratio
  `d / r_s` between a black hole and any other body and the largest `v / c`. The CLI
  warns once when the ratio falls below 10 or `v / c` exceeds 0.3, because 1PN is
  then not trustworthy (documented, not an error).

### 4.4 Input, output and diagnostics

- R12. **1PN conserved quantities.** With `speed_of_light` set, diagnostics report
  the 1PN energy and 1PN linear momentum (the quantities the EIH Lagrangian
  conserves) instead of the Newtonian ones; the Newtonian columns remain, and the
  drift is computed on the 1PN energy plus `lost_energy`. In these runs `lost_energy`
  is itself measured with the 1PN energy (`E_before - E_after` of the merges, both
  including the `1/c^2` terms), so a merge does not move `E + lost_energy`. *(Amended
  after milestone 5: the first implementation used the Newtonian bookkeeping of spec
  002, which made `E + lost_energy` jump at every merge.)*
- R13. Binary snapshot format v3: v2 plus a per-body flag array (`kind`: 0 ordinary,
  1 black hole). The writer produces v3; the reader still reads v1 and v2. The CSV
  gains a `kind` column.
- R14. New built-in scenarios: `perihelion-precession` (a planet around a star with
  exaggerated relativity) and `black-hole-accretion` (a star cluster around a
  black hole that swallows what falls in).

## 5. Non-functional requirements

- N1. **Determinism**: PN accelerations, accretion outcomes and surviving ids are
  bitwise identical for any thread count.
- N2. **Portability and tooling** unchanged (Linux, Windows, macOS; GCC, Clang, MSVC;
  ASan, UBSan, TSan clean).
- N3. **No per-step allocation** in the PN kernel and in `pn_verlet`.
- N4. **Validation**: every new key is validated before the run starts, with a
  message that names the key (spec 002 R17 style).
- N5. **Backward compatibility**: scenarios without `speed_of_light` run exactly as
  in v0.2 (bitwise identical results), and spec 001 and 002 acceptance tests still pass.

## 6. Acceptance criteria

Thresholds marked **[calibrate]** are initial targets; the first milestone that can
measure them must confirm or amend them with the measured values recorded here, as in
specs 001 and 002. Criteria that cannot be checked on the 4-thread development machine
are not allowed.

### Post-Newtonian force
- A1. **Newtonian limit.** With `c = 1e12` the PN accelerations equal the Newtonian
  ones within a relative 1e-15 on a random 200-body cluster.
- A2. **Two-body formula.** For two bodies the kernel matches the closed-form 1PN
  relative acceleration of Blanchet (LRR, two-body 1PN equation) within 1e-12 relative
  (the two formulas differ only by terms of order `1/c^4`, so the test uses a large `c`
  and compares the `1/c^2` coefficient).
- A3. **Perihelion precession.** A planet (mass ratio 1e-6) on an orbit with
  `e = 0.5` and `G M / (c^2 a) = 1e-3` advances its pericentre by
  `6 pi G M / (c^2 a (1 - e^2))` per orbit within 2%, measured over 10 orbits from the
  angle of the relative position at each pericentre passage.
  *Measured in milestone 3:* -0.77% (predicted 2.5133e-2 rad, measured 2.4939e-2). The
  difference is the next post-Newtonian correction: it shrinks with epsilon (-0.14% at
  epsilon = 1e-4).
- A4. **Conserved quantities.** For two bodies (masses 1 and 0.3, `e = 0.5`, `a = 1`) over
  20 orbits, the 1PN energy and the 1PN momentum are conserved to order `1/c^4`, because
  the kernel substitutes Newtonian accelerations (ADR 0010):
  - at `G M / (c^2 a) = 1e-3` the relative 1PN energy drift is below 5e-4 and at least 50x
    smaller than the oscillation of the Newtonian energy;
  - the drifts of the 1PN energy and of the 1PN momentum fall by at least 50x when epsilon
    falls by 10x (they scale as epsilon^2, while the Newtonian energy deviation scales as
    epsilon); at epsilon = 1e-4 the 1PN momentum drift is below 1e-5.
  *Calibrated in milestone 3, measured:* 1PN energy drift 1.6e-4 at epsilon = 1e-3 and
  1.6e-6 at 1e-4 (and 2.2e-2 at 1e-2), Newtonian energy deviation 2.5e-2 at 1e-3, 1PN
  momentum drift 7.6e-5 at 1e-3 and 7.7e-7 at 1e-4 (Newtonian momentum deviation 1.7e-4 at
  1e-3). The original targets (1e-9 and 1e-12) assumed an exactly conserved quantity; the
  truncated equations conserve it only to `O(epsilon^2)` with a coefficient of about 160
  (the pericentre of an `e = 0.5` orbit sees an epsilon several times larger than the
  orbit average). The drift is independent of the time step (checked at two steps), so it
  is the truncation and not the integrator.
- A5. **Determinism.** PN accelerations and a 1,000-step run are bitwise identical
  for 1, 2, 4 and 8 logical threads.

### Integrator
- A6. `pn_verlet` is second order: halving the step divides the position error by a
  factor in [3.5, 4.5]. (Measured against a 64x finer reference over one orbit with
  `e = 0.5`, epsilon = 1e-2: see the test; the ratio is in range.)
- A7. With `c -> infinity` a `pn_verlet` run equals the drift-kick-drift Verlet method
  (drift `dt/2`, kick `dt`, drift `dt/2`) within round-off. (Amended in milestone 3: the
  original text said Velocity Verlet, which is the kick-drift-kick composition. The two
  are both second order and symmetric but are different maps, so they do not agree to
  round-off.) *Measured:* agreement better than 1e-12 over 500 steps with `c = 1e12`;
  every step takes 2 or 3 force evaluations.
- A8. A non-converging implicit step stops the run with an error naming the
  iteration limit (tested with a deliberately violent configuration).

### Black holes
- A9. `r_s = 2 G M / c^2` is exact to 1 ulp, derived from mass and `c` at load time.
  *Measured in milestone 4:* within 1 ulp on 20,000 random inputs (error-free products).
- A10. *(Measured in milestone 4: the merge conserves mass and momentum to round-off, id and
  radius exact; tested directly and on a 2,500-step radial infall.)* A body on a radial infall into a black hole is absorbed at `d < r_s + r`; mass
  and linear momentum are conserved to 1e-14 relative, the black hole keeps its id,
  and its new radius is `2 G M_total / c^2`.
- A11. *(Verified in milestone 4 on a 41-body cluster with several absorptions; also bitwise
  identical lost energy.)* A cluster with a black hole and collisions enabled produces identical
  results for 1, 2 and 4 threads, including which bodies are absorbed.
- A12. *(Milestone 4: the CLI warning is printed once at the end of the run.)* `d / r_s` and `v / c` diagnostics are correct for a configuration with
  known values, and the CLI warns exactly when the thresholds of R11 are crossed.

### Input, output and quality
- A13. Snapshot v3 round-trips bit for bit including `kind`; v1 and v2 files still
  read (the committed fixtures from specs 001 and 002 are kept).
- A14. Invalid combinations are rejected naming the keys: `speed_of_light` with
  `barnes_hut`, with `hermite4`/`yoshida4`/`leapfrog`/`velocity_verlet`; `black_hole`
  without `speed_of_light`; `black_hole` with `radius`; `black_hole` with zero mass;
  `speed_of_light <= 0`.
- A15. Scenarios without `speed_of_light` reproduce v0.2 results bitwise (the
  existing tests of specs 001 and 002 pass unchanged).
- A16. New tests pass under ASan, UBSan and TSan; the no-allocation tests (N3) cover
  the PN kernel and `pn_verlet`.
- A17. In a 1PN run, the 1PN energy plus `lost_energy` is the same before and after a
  collision stage (to 1e-12 relative), for absorptions and for merges of ordinary
  bodies, including several merges in one stage.

## 7. Decisions needed from the project owner

Recommendations are marked (R). Each changes the scope materially.

1. **PN order.** (R) 1PN conservative dynamics only (EIH). This gives perihelion
   precession and a consistent framework, and every claim is checkable against an
   analytic result. 2.5PN (gravitational-wave inspiral) is the feature most people
   expect from "black holes", but its N-body form is not standard; it would be a
   two-body-only special case. Alternatives: add pairwise 2.5PN for two bodies in
   this spec (about 25% more work, cannot be tested against an N-body reference), or
   defer it to its own spec (R).
2. **Force model.** (R) Direct only. A PN tree code would need a quadrupole-free
   multipole treatment of velocity-dependent terms; not worth it at v0.3 scale.
3. **Horizon model.** (R) The horizon is an absorbing sphere of radius `r_s` in
   harmonic coordinates, implemented as a collision radius. This is a Newtonian-style
   accretion approximation and not exact general relativity; validity warnings (R11)
   make that visible. Alternative: no accretion at all (only precession), which is
   simpler but loses the "event horizon" the project is named for.
4. **Integrator.** (R) A new second-order `pn_verlet` with implicit velocity update.
   Alternative: reuse Hermite4 by deriving the jerk of the PN force, which is
   algebraically heavy and error-prone.

## 8. Open questions

- ~~The exact form of the 1PN conserved energy and momentum for N bodies.~~ Resolved in
  milestone 2 (T7): `E_1` and `P_1` are derived from the EIH Lagrangian by
  `tools/derive_1pn.py` and given in `src/physics/post_newtonian.hpp`; the kernel and the
  derivation agree with Blanchet's two-body formula to 1.7e-15 (ADR 0010). A4 still has to
  be measured in milestone 3.
- **Resolved in milestone 5 (T24): always explicit, no default (ADR 0012).** Whether `speed_of_light` should have a default in "natural" scenarios (for example
  `c = 1e4` for solar-system-like units) or always be explicit. Recommendation:
  always explicit.
