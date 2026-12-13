# ADR 0007: Octree built from Morton-sorted bodies

Status: Accepted (spec 002, milestone 3)

## Context
Barnes-Hut needs a tree that is cheap to rebuild every step, cache friendly,
allocation free after warm-up and, above all, identical for any thread count.

## Decision
Quantize positions inside the bounding cube, compute a Morton (Z-order) key per
body, stably sort bodies by key and build the tree from the sorted keys. Nodes
live in flat reusable arrays. Subtrees below a fixed depth are built in
parallel into pre-assigned ranges. The tree depends only on positions.

## Consequences
- Determinism does not rely on thread scheduling.
- Traversal visits bodies in Morton order, improving locality.
- Positions are quantized to the key resolution, so a depth limit and an
  identical-position rule are required (spec 002 R2).

## Outcome (measured in milestone 3)
- Sorting by the total order `(key, index)` makes the result unique, so a chunked
  parallel sort with pairwise merges is deterministic by construction.
- Subtrees are built into per-task buffers and copied into their final
  preorder position; a test proves the parallel tree is bit-identical to the
  serial one for uniform, clustered, coincident, massless and degenerate inputs.
- The parallel build is only modestly faster (1.3x with 4 threads at 100,000
  bodies) and is enabled above 32,768 bodies. A first version was slower than
  serial because of false sharing in the bounding-box reduction (partial results
  of neighbouring threads on one cache line); profiling found it.
- The force traversal, not the build, dominates (about 95% of a step), and uses
  dynamic scheduling for load balance.
