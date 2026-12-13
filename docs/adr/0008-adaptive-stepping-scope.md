# ADR 0008: Shared adaptive step with Hermite4

Status: Proposed (spec 002)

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
