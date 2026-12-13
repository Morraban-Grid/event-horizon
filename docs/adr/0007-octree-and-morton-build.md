# ADR 0007: Octree built from Morton-sorted bodies

Status: Proposed (spec 002)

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
