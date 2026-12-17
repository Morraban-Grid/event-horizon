# 004 - Implementation plan

## Architecture changes

- New static library `eh_view` (`src/view/`), no graphics dependency:
  - `frame_source.*`: concept `FrameSource` and two models, `ReplaySource` (reads
    `.ehs` through the existing `BinarySnapshotReader`) and `LiveSource` (see 3).
  - `camera.*`: orbit camera, projections, follow targets, auto-framing.
  - `scene.*`: culling, sprites, colours, trails (`TrailStore`, ring buffers keyed by id),
    picking, black-hole lensing offsets. Pure functions over a frame and a camera.
  - `playback.*`: the time-control state machine (R10, A15).
  - `soft_renderer.*`: deterministic CPU rasteriser into an `Image` (RGBA8).
  - `png.*`: PNG encoding around the vendored `stb_image_write`.
- New target `eh_view_gl` (`src/view/gl/`): GLFW window, glad loader, instanced sprite and
  trail shaders, ImGui HUD. Links `eh_view`, GLFW and OpenGL; built only with
  `EH_BUILD_VIEWER`.
- New executable `event-horizon-view` (`src/app/view_main.cpp`) with subcommands `replay`,
  `run`, `screenshot`. `event-horizon` is not touched; the only change to `eh_core` is an
  optional observer hook in `RunOptions`, needed by live mode (N1, N7).
- `tools/solar_system.py` generates the `solar-system` scenario from orbital elements;
  `tools/s2_scenario.py` generates `s2-sgr-a`.

## Key design decisions

1. **Scene first, API second.** All logic that can be wrong (projection, culling,
   picking, trails, colours, framing, time control) is CPU code tested without a
   window. The OpenGL layer only uploads the sprite and trail arrays the scene built.
2. **Struct-of-arrays sprites.** The scene fills `x, y, depth, radius_px, colour` arrays
   in a reused buffer; the software renderer and the GL instance buffer read the same
   arrays, so the two renderers cannot disagree about what is drawn.
3. **Software renderer determinism.** Scanline-based, one thread per horizontal band,
   fixed order of sprites (by depth, then id); additive glow accumulates in a float
   buffer converted to 8 bits once at the end; this file is compiled with
   `-ffp-contract=off` so FMA does not change results across machines.
4. **Live hand-off.** The simulation thread writes into a small ring of frame buffers
   (triple buffering: writing, ready, displaying) exchanged through one atomic. (Amended
   in milestone 5: the first plan reused `SpscQueue`, but a FIFO delivers the oldest frame
   and fills up, the opposite of "latest wins".) No locks in the hot path; frame data is copied once into the
   buffer. The simulation thread is the owner of the run; the viewer only observes.
5. **Trails.** One ring buffer per body in a single contiguous array (`n x trail_length x 3`
   floats, allocated when the first frame arrives). Bodies are looked up by id through a
   dense map; a removed body's trail is dropped at the next frame. Float storage is
   enough for display; picking and framing use the doubles of the frame.
6. **Lensing effect.** For each black hole, sprites inside a radius of `8 r_s` on screen
   are displaced along the line to the hole by `k r_s^2 / d` pixels (clamped). It is
   cheap, deterministic and visibly "bends" the stars; it is labelled as artistic.
7. **Units and scales.** The viewer is unit-free: it draws coordinates as given. Only the
   HUD labels time and length with the scenario's units if the scenario declares them
   (an optional `units` string from the TOML header, ignored by the core).

## Milestones

1. **Scene and camera (T1-T6)**: `eh_view` skeleton and CMake option, frame sources
   (replay), camera, scene with culling, sprites, colours, picking, auto-framing (A1-A6).
2. **Software renderer and screenshots (T7-T11)**: rasteriser, black-hole effect, trails,
   PNG, `screenshot` command, determinism and content tests, no-allocation test (A7-A10, A13).
3. **Interactive viewer (T12-T16)**: GLFW window, GL renderer, ImGui HUD, playback
   controls and seek, replay of any file, the smoke test under llvmpipe (A11, A15).
4. **Trails, black-hole look and LOD in GL (T17-T19)**: parity with the software
   renderer on the shared criteria, level of detail for large N (A12, R8, R9).
5. **Live mode (T20-T23)**: hand-off, `run` command, pause-sim, clean shutdown, TSan
   (A14, A16).
6. **Scenarios, docs, CI (T24-T28)**: `solar-system`, `s2-sgr-a`, README with the
   screenshots requested at the end of spec 003, ADRs 0013 to 0015, CI on three
   platforms, spec amendments with measured values (A17-A19).

## Risks

- **No GPU or display on the development machine** (WSL2). Mitigation: the software
  renderer and the headless scene carry nearly every criterion; the GL path is a thin
  layer checked by a smoke test under llvmpipe, and compared against the software renderer.
- **Cross-platform floating-point differences in the reference image** (A7). Mitigation:
  contraction disabled, only IEEE operations and `sqrt`; no `sin`/`cos`/`exp` in the
  per-pixel path (tables built with integer arithmetic or a fixed polynomial); if
  a platform still differs, the reference is compared with a tolerance of 1 level
  and the byte-exact check stays on the development platform (decided at T9).
- **Threading bugs in the live hand-off.** Mitigation: the simplest possible protocol
  (three slots), TSan from the first commit of that milestone, a stress test with a
  slow and a fast consumer.
- **Dependency weight** (GLFW, ImGui) and network at configure time. Mitigation:
  `EH_BUILD_VIEWER` is optional and the rest of the build never needs them.
- **Scenario data accuracy.** Mitigation: values are checked against Kepler's third law
  and, for S2, against the published precession; the source is named in the file.
- **Scope creep toward "pretty".** Mitigation: the non-goals of section 2; looks are
  judged only by the criteria of A7 and A8.
