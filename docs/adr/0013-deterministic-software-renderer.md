# ADR 0013: A deterministic software renderer next to the OpenGL one

Status: Accepted (spec 004, milestones 2 to 4)

## Context
Rendering code needs tests, CI machines have no GPU, and the images in the README should be
reproducible by anyone. OpenGL output depends on the driver.

## Decision
- All decisions about what to draw (projection, culling, sprites, trails, lensing) are made
  once, in CPU code that builds a `Scene`. Two renderers draw that scene.
- The software renderer is the reference. It gives the same bytes for any thread count and
  is compiled without floating-point contraction. Committed reference images are compared
  with a tolerance of one level, because `sin` and `cos` differ between C libraries.
- The OpenGL renderer is tested against it pixel by pixel, under Mesa llvmpipe.
- Screenshots always use the software renderer, also from the interactive viewer.

## Consequences
- Rendering criteria are checkable without a GPU or a display.
- Every visual feature is implemented twice (CPU and shader); the parity tests keep the two
  from drifting apart.
