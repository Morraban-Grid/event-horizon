# ADR 0009: Merge-only collisions and snapshot format v2

Status: Accepted (spec 002, milestones 5 and 6)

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

## Outcome
- `lost_energy` is the sum of `E_before - E_after` over the merges and **can be
  negative**: replacing two bodies by a point removes their mutual binding energy
  and moves mass relative to the others, which raises the potential. In a
  dense 150-body test cluster with 6 merges it was -21.3, and `E + lost_energy` still held to 3e-11 with direct forces (4.7e-6 with
  Barnes-Hut, whose forces are approximate).
- Snapshot v2 frame: step, time, body count, ids, then mass, radius, positions and
  velocities. The reader validates the count against the bytes left in the file
  before allocating, so a corrupt count cannot trigger a huge allocation, and it
  rejects repeated ids. Ids must be strictly increasing, which compaction keeps.
- A v1 file produced by the v0.1 layout is committed under `tests/data/` (with the
  script that regenerates it) so backward compatibility is tested against bytes
  the current writer did not produce.
- Detection and resolution run after every step. The close-encounter limiter is
  applied only to adaptive runs: a fixed-step run keeps its `dt`.
