# ADR 0009: Merge-only collisions and snapshot format v2

Status: Proposed (spec 002)

## Context
Collisions change the number of bodies, so snapshots and diagnostics can no
longer assume a fixed N, and results must stay deterministic in parallel.

## Decision
- Collisions only merge bodies (conserving mass, momentum and centre of mass),
  ignoring spin. Detection is parallel; resolution is serial in a fixed order.
- Bodies keep a stable `id`. Energy removed by merges is accumulated in
  `lost_energy` so conservation can still be verified.
- Binary snapshot format v2 stores the body count and ids per frame. The reader
  keeps supporting v1.

## Consequences
- Fully deterministic outcomes for any thread count.
- Angular momentum about the centre of mass is not conserved by a merge (spin is
  discarded); documented and not part of the acceptance criteria.
- Tunnelling is possible with fixed steps and Barnes-Hut (spec 002 R15).
