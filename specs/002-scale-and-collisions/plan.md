# 002 - Implementation plan

## Architecture changes

```
src/spatial/   Octree (Morton-ordered build, SoA nodes), traversal, neighbour query
src/physics/   force_model.hpp (concept, DirectForce, BarnesHutForce)
               yoshida4, hermite4, timestep (Aarseth)
               collisions (detection, merge resolution)
src/core/      Bodies gains id + radius, stable erase
src/io/        scenario keys, binary format v2, CSV ids
src/sim/       time loop with end_time, clipped steps, collisions stage
```

## Key design decisions

- **ForceModel concept.** `compute(const Bodies&, Accelerations&)`; a second
  concept `JerkForceModel` adds `compute(bodies, acc, jerk)`. Integrators become
  `step(bodies, acc, force, dt)`. `DirectForce` is built from `GravityParams`,
  so existing call sites change by one line and all v0.1 tests are reused.
- **Octree layout.** Bodies are sorted by Morton (Z-order) key of their quantized
  position; the sorted order doubles as a cache-friendly traversal order. Nodes are stored
  in one flat array of structs in depth-first preorder (a traversal reads every
  field of a node, so one record per node beats separate arrays), with a `skip`
  index past each subtree so traversal needs no stack. Reused between
  evaluations (N3). The tree is built from
  the sorted keys, so it depends only on positions, never on thread count.
- **Parallel build.** Keys are computed in parallel; sorting uses a deterministic
  stable sort (parallel merge sort on fixed chunk boundaries, or radix sort);
  the top levels are built serially and the subtrees below a fixed depth are
  built in parallel into pre-assigned node ranges. Result is identical for any
  thread count (R4).
- **Traversal.** Iterative with an explicit stack per logical thread, parallel
  over bodies (each `a_i` written by one thread, like the v0.1 kernel). Bodies
  are visited in Morton order for locality and results are written back by
  original index.
- **Jerk kernel.** Direct O(N^2) kernel computing `a_i` and `j_i` in the same
  pass; only the direct model implements `JerkForceModel`.
- **Hermite4 with Aarseth step.** Predict, evaluate, correct once (PEC), derive
  snap and crackle from the corrector, apply the Aarseth criterion for the next
  shared step. The step is bounded above by `dt`, clipped to the next output
  time, and (with collisions) by the R15 limiter computed in the same O(N^2) pass.
- **Collisions.** Detection produces per-logical-thread pair lists in reusable
  buffers, concatenated in thread order and sorted by `(id_a, id_b)`. Resolution
  is serial. After a pass with merges, bodies are compacted in place (stable),
  accelerations are recomputed, and integrator caches (Verlet and Hermite
  previous values) are invalidated through a `reset()` hook.
- **Snapshot format v2.** Per frame: `uint64 step`, `float64 time`, `uint32 n`,
  `uint32 ids[n]`, then the seven double arrays. Header version 2, same magic.
  The async writer pools are sized for the initial N; N only decreases.
- **Diagnostics.** Unchanged exact O(N^2) potential, evaluated every
  `diagnostics_interval` steps; `lost_energy` added to the diagnostics row.

## Milestones

1. **Foundation (no behaviour change):** `Bodies` ids and radii, `ForceModel`
   concept, `DirectForce`, refactor integrators and driver; every v0.1 test
   passes unchanged (A18).
2. **Barnes-Hut:** octree build (serial first), monopole traversal, tests for
   A1, A2, A3, A6 and N3.
3. **Parallel build and performance:** Morton sort, parallel subtree build,
   benchmarks and scaling (A4, A5); calibrate thresholds.
4. **Integrators and adaptive stepping:** Yoshida4, jerk kernel, Hermite4,
   Aarseth step, clipped steps (A7 to A11).
5. **Collisions:** detection, merge resolution, bookkeeping, compaction,
   limiter (A12 to A16).
6. **I/O and driver:** scenario keys and validation, binary v2 with v1 reader,
   CSV ids, `end_time`, `diagnostics_interval`, CLI warning (R17 to R19, A17).
7. **Scenarios, docs, CI:** the three scenarios (R20), benchmarks, sanitizer
   coverage, README, ADRs, spec amendments with measured values.

## Risks

- **Thresholds written before measuring** may be wrong, as happened with spec
  001 A4. Mitigation: the **[calibrate]** marks and the amendment rule in section 6.
- **Bitwise determinism of the parallel tree build** is the hardest requirement;
  mitigate with a build whose structure depends only on sorted keys, and test
  against a serial reference build.
- **Barnes-Hut is not antisymmetric**, so energy and momentum behave differently
  from `direct`; tests and docs must say so (A6).
- **Tunnelling** in fixed-step collisions with `barnes_hut` is inherent; it is a
  documented limitation, not a bug.
- **Compile times and test time** grow; keep heavy cases (N = 100,000) in
  benchmarks, not in unit tests.
