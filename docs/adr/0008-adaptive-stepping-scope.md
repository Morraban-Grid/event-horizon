# ADR 0008: Shared adaptive step with Hermite4

Status: Accepted (spec 002, milestone 4)

## Context
Eccentric orbits and close encounters need small steps only near pericentre.
Symplectic integrators lose their long-term energy behaviour when the step
changes arbitrarily.

## Decision
Adaptive stepping applies to Hermite4 only, with one shared step chosen by the
Aarseth criterion. Symplectic integrators keep a fixed step. Individual (block)
time steps are out of scope for v0.2.

## Consequences
- Simple, deterministic and thread-independent scheduling.
- Poor efficiency for systems with a huge range of time scales; revisit with
  block steps in a later spec if needed.
- `hermite4` needs jerks, which only the direct force model provides.

## Outcome (measured in milestone 4)
- Hermite4 and Yoshida4 are fourth order in practice (convergence ratio 16.0 and
  16.4 against the ideal 16).
- The Aarseth criterion is applied to the snap extrapolated to the end of the
  step. The last step before an output time is clipped, and a step that would
  leave less than its own length is halved, because the corrector divides by
  dt^3 and a sliver step would amplify round-off.
- On an e = 0.9 orbit the adaptive step needs 45x fewer steps than fixed
  Velocity Verlet for the same energy error, but the error grows linearly with
  time (about 2.6e-5 per orbit at the default `eta`), so Hermite4 is the tool
  for eccentric orbits over tens of orbits, not for very long runs.
- Rejecting `hermite4` with Barnes-Hut is enforced by the type system, not by a
  runtime check, at library level.
