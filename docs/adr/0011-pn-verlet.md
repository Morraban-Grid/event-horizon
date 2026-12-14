# ADR 0011: A second-order integrator with an implicit velocity kick

Status: Accepted (spec 003, milestone 3)

## Context
The 1PN force depends on the velocities, so the kick-drift-kick Verlet scheme
(which needs a force that depends on positions only) loses its symmetry and its
long-term energy behaviour. Hermite4 would need the jerk of the PN force.

## Decision
`PnVerlet`: drift(dt/2), kick(dt), drift(dt/2), where the kick is the implicit
midpoint rule in the velocity, `v' = v + dt a(x_h, (v + v')/2)`, solved by fixed-point
iteration starting from `v' = v`. The kick is time-symmetric, so the step is too.
Convergence is declared when the largest velocity change of a sweep is at most
`1e-14 max|v|`; after 20 sweeps without convergence the step restores the state it
was given and throws `Error` (a non-converged step is never accepted).

## Outcome (measured)
- Second order (error ratio when halving the step in [3.5, 4.5]).
- 3 force evaluations per step on the orbits tested (2 when the force does not depend
  on the velocity).
- The map is drift-kick-drift, not kick-drift-kick, so with `c -> infinity` it equals
  the drift-kick-drift Verlet method, not Velocity Verlet (spec 003 A7 amended).
- Perihelion precession of an `e = 0.5` orbit agrees with `6 pi G M / (c^2 a (1-e^2))`
  to 0.77% at `G M / (c^2 a) = 1e-3` (0.14% at 1e-4).
- The 1PN energy drift over 20 orbits is `~160 epsilon^2` and independent of the step:
  it comes from the 1PN truncation of the equations of motion (Newtonian accelerations
  substituted into the correction), not from the integrator. Spec 003 A4 was
  recalibrated accordingly.

## Consequences
- Fixed step only. Adaptive steps would need a different design (variable-step
  symmetric schemes are not time-reversible without extra care).
- The iteration can fail for very large steps or speeds near `c`; the error message
  says so. Choose `dt` small compared with the shortest dynamical time.
