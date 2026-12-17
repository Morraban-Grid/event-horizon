# 004 - Real-time visualization and new scenarios (v0.4)

Status: Implemented (v0.4, milestones 1-6). Approved 2026-12-14. All recommendations of section 7 were accepted: OpenGL 3.3 + GLFW +
glad + Dear ImGui, a deterministic software renderer, replay first then live, an artistic
black-hole effect, mean orbital elements, ImGui for the HUD. Section 8 questions stay open.

Builds on [001](../001-core-nbody/spec.md), [002](../002-scale-and-collisions/spec.md) and
[003](../003-post-newtonian-black-holes/spec.md).

## 1. Summary

Everything so far is headless: the user reads CSV files. This spec adds the first way to
*see* a simulation:

1. **A viewer** (`event-horizon-view`), a separate executable that plays back a snapshot
   file or runs a scenario live, with an orbiting camera, time controls, trails and a HUD.
2. **A software renderer** that draws the same scene to a PNG without a GPU or a display,
   so screenshots (and the README images promised at the end of spec 003) can be made on
   any machine, in CI, and compared in tests.
3. **Two new scenarios**: `solar-system` and `s2-sgr-a` (the star S2 around the black
   hole at the centre of the Milky Way, with its 1PN precession).

The simulation core stays headless (constitution, principle 3): nothing in `eh_core`
depends on graphics. The viewer is an optional target.

## 2. Goals and non-goals

Goals:
- Watch a run: bodies, kinds (star, planet, black hole), trails, time and energy drift.
- Interactive, smooth playback of the scenarios shipped so far, up to 10,000 bodies.
- Render a black hole recognisably (dark disc, bright rim) and say honestly that it is an
  artistic approximation.
- Everything testable without a GPU: the scene logic is pure CPU code with unit tests, and
  there is a deterministic offscreen renderer.
- v0.1 to v0.3 behaviour and file formats are unchanged. The viewer only reads them.

Non-goals (each its own future spec if wanted):
- Ray-traced or general-relativistic imaging (geodesics, accretion-disc emission, Doppler
  beaming). The black-hole look is a screen-space effect, not a physical image.
- A scenario editor, mouse-driven body creation, VR, recording video (screenshots only).
- Vulkan, Metal or DirectX backends; mobile or web targets.
- Rendering more than about 100,000 bodies interactively.

## 3. Definitions

- **Frame**: one snapshot, `(step, time, bodies)` as in the binary format (version 1 to 3).
- **Scene**: the CPU description of what to draw for one frame: camera, per-body sprites,
  trails and HUD values. Independent of any graphics API.
- **Sprite**: a body drawn as a disc of at least `min_pixels` pixels, so that tiny bodies
  stay visible. Its true size is `radius`; a black hole's disc is its horizon `r_s`.
- **Trail**: the last `trail_length` positions of a body, drawn as a fading polyline.
- **Playback speed**: simulated time per wall-clock second, as a multiple of a base rate.

## 4. Functional requirements

### 4.1 Frame sources

- R1. **Replay.** `event-horizon-view replay snapshots.ehs` reads a binary snapshot file
  (version 1, 2 or 3) and plays its frames. Frames with a changing body count (merges)
  are supported: the body is followed by its id, and a body that disappears is simply
  not drawn after its last frame. Trails keyed by id survive merges of other bodies.
- R2. **Live.** `event-horizon-view run scenario.toml` runs the simulation on its own
  thread and shows the newest frame. The simulation never waits for the viewer, and the
  viewer never blocks the simulation (ADR 0004 style: bounded SPSC hand-off, latest frame
  wins, frames dropped when the viewer is slower). Closing the window stops the run
  cleanly and does not corrupt the output files.
- R3. A frame source is a concept (`next frame, seek, size`); the scene, the controls
  and the renderers know nothing about files or threads. Replay supports seeking by
  frame index; live does not.

### 4.2 Scene and camera

- R4. **Camera.** Orbit (yaw and pitch) around a target, zoom (logarithmic) and pan.
  Targets: the origin, the centre of mass, the most massive body, or a chosen body id
  (follow mode; if the body disappears the camera falls back to the centre of mass).
  Perspective projection with a configurable field of view; an orthographic toggle.
- R5. **Auto-framing.** On load, the camera is placed so that every body inside the 95th
  percentile of the distance from the centre of mass is visible. A key re-frames.
- R6. **Sprites.** Size in pixels is `max(min_pixels, projected radius)`. Colour comes from
  the kind and the mass: black holes black with a bright rim, other bodies on a
  documented ramp by mass (log scale). Bodies behind the camera or outside the
  frustum are culled before drawing.
- R7. **Trails.** Per-body ring buffer of `trail_length` positions (default 200, `0`
  disables), sampled once per displayed frame, drawn with alpha falling to 0 at the tail.
  Memory is allocated once per body. Trails of more than 2,000 bodies are off by default.
- R8. **Black-hole look.** A black hole is drawn as a black disc of its projected horizon
  radius with a bright ring slightly outside it and a soft glow; nearby sprites are
  and their trails are displaced radially by a lensing-like screen-space offset `~ r_s^2 / d` (clamped) so
  that light appears to bend. The HUD states "artistic approximation, not GR imaging"
  while a black hole is on screen. It is on by default and can be disabled.
- R9. **Level of detail.** Above 20,000 visible bodies sprites are drawn as single-pixel
  points with additive blending and trails are disabled, so the frame time is bounded.

### 4.3 Controls and HUD

- R10. **Time controls.** Pause, resume, single step (forward in replay, one displayed
  frame in live), playback speed ×0.25 to ×16, restart, and in replay seek by frame
  (slider and keys). Pausing a live run pauses the *display*; the simulation continues
  unless `--pause-sim` is given, which stops the simulation thread (the thread waits on
  a condition, it does not spin). *Clarified in milestone 5:* playback speed and restart
  are replay-only, since a live view always shows the newest frame. With `--pause-sim`,
  a single step advances the simulation by one integrator step and shows the result.
- R11. **HUD.** Step, time, body count, merges so far, energy drift, frames per second,
  playback speed, camera target, and for post-Newtonian runs the validity indicators of
  spec 003 R11 (`d / r_s`, `v / c`), turning red outside their range.
- R12. **Picking.** Clicking a body selects it and shows id, kind, mass, radius, speed and
  distance to the camera target. Picking is exact on the CPU (nearest sprite centre
  within its pixel radius, ties by smaller id) and independent of the renderer.
- R13. Keyboard and mouse bindings are documented in `--help` and in the README, and
  listed in the HUD under a help toggle.

### 4.4 Renderers

- R14. **OpenGL renderer.** OpenGL 3.3 core profile, instanced sprites, one draw call
  for the bodies and one for the trails per frame, no per-frame allocation after warm-up.
  Window creation and input go through GLFW. Resizing, minimising and high-DPI displays
  work. *Amended in milestones 3 and 4:* the bodies take two instanced draw calls over one
  buffer, not one, because every glow is drawn below every disc (as in R15), with the
  trails in between. Blending happens in a half-float framebuffer that is converted to
  8 bits once, as in the software renderer. The HUD's
  merges, energy drift and validity indicators are read from the `diagnostics.csv` next to
  the snapshot file, which does not carry them; without the file the HUD says so.
- R15. **Software renderer.** A CPU rasteriser draws the same scene into an RGBA8 image:
  discs with anti-aliased edges, additive glow, trails as anti-aliased lines, the black
  hole effect of R8. It needs no GPU, no display and no OpenGL. It is deterministic:
  the same scene gives the same bytes on every run, any thread count and any machine
  with IEEE 754 doubles (floating-point contraction disabled in this file; see ADR 0013).
- R16. **Screenshots.** `event-horizon-view screenshot snapshots.ehs --frame N -o img.png`
  renders frame `N` (or `--time T`, nearest frame) with the software renderer, at a given
  `--size WxH` (default 1280x720), `--camera` options (yaw, pitch, zoom, target) and
  `--trails`. In the interactive viewer a key saves the current view through the same
  path (software renderer, so the saved image does not depend on the GPU).
- R17. PNG is written by a small vendored single-header encoder (`stb_image_write`,
  pinned, MIT or public domain). No other image dependency.
- R18. **Graceful absence.** If the viewer was built without the graphics libraries, or no
  display or OpenGL 3.3 context is available, `replay` and `run` fail with a message that
  suggests `screenshot`, which always works.

### 4.5 Build and packaging

- R19. CMake option `EH_BUILD_VIEWER` (default ON when GLFW can be fetched, OFF
  otherwise, never an error). With the option OFF, or on a machine without a graphics stack, the
  project builds exactly as in v0.3. The scene, software renderer and PNG writer live in
  a static library `eh_view` that does not link OpenGL or GLFW, so their tests run
  everywhere. Only the thin `eh_view_gl` target needs a display.
- R20. New dependencies, pinned by `FetchContent` (ADR 0006): GLFW 3.4, glad (generated
  GL 3.3 core loader, committed), Dear ImGui (HUD and controls), `stb_image_write`.

### 4.6 Scenarios

- R21. **`solar-system`**: the Sun and the eight planets (no moons, no asteroids), Newtonian,
  initial state derived from the mean orbital elements at the epoch J2000 of one named
  published source (recorded in the file header and in ADR 0014), converted by a script
  kept under `tools/`. Units: AU, solar masses, years with `G = 4 pi^2`. Integrator
  `yoshida4`, fixed step of 1/1000 of a year, 100 years.
- R22. **`s2-sgr-a`**: the star S2 orbiting the black hole Sgr A* (`M = 4.261e6` solar
  masses, `a = 1031.3` AU, `e = 0.884649`, period 16.05 years, from Table E.1 of GRAVITY
  Collaboration 2020, cited in the header; *amended in milestone 6:* the draft said
  `a = 1000` AU, which with this mass would give a period of 15.3 years), with `speed_of_light` set to `c` in AU per year and `pn_verlet`. S2 is a
  1 solar mass test body. It runs for 10 periods with `collisions = true`; its
  pericentre (about 120 AU, about 1400 `r_s`) stays far from the horizon, so no
  accretion happens. The 1PN pericentre advance per orbit is
  `6 pi G M / (c^2 a (1 - e^2))`, about 12 arcminutes, which is the number the GRAVITY
  collaboration reported in 2020.
- R23. Both scenarios are added to `scenarios/` and to the README table with their
  measured run time, as for the previous ones.

## 5. Non-functional requirements

- N1. **Headless core.** `eh_core` does not link, include or depend on any graphics
  header; a test checks that its link line and its public include tree contain no
  graphics library.
- N2. **Determinism of the scene.** Scene construction (culling, sprite order, colours,
  trails, picking) is a pure function of the frame, the camera and the options; the
  result does not depend on the thread count.
- N3. **No per-frame allocation** in scene construction and in both renderers after
  warm-up (the allocation probe of spec 002 N3), with a fixed body count and trail length.
- N4. **Responsiveness.** Closing the window or pressing Escape ends the program within
  one second, also during a live run (the simulation thread is joined, the writers are
  flushed).
- N5. **Portability.** Linux, Windows and macOS; GCC, Clang and MSVC. The software
  renderer and the scene tests run on all of them. The OpenGL renderer needs a 3.3 core
  context (macOS: forward compatible).
- N6. **Sanitizers.** The `eh_view` tests pass under ASan, UBSan and TSan, including the
  live hand-off between the simulation and display threads.
- N7. **Backward compatibility.** Without `EH_BUILD_VIEWER` or without using the viewer, nothing
  changes: the existing tests of specs 001 to 003 pass unchanged and `event-horizon`
  accepts exactly the same options.

## 6. Acceptance criteria

Thresholds marked **[calibrate]** are initial targets; the first milestone that can
measure them must confirm or amend them with the measured values recorded here, as in
specs 001 to 003. Criteria that cannot be checked on the 4-thread development machine
(which may have no GPU) are not allowed: the interactive OpenGL path is therefore
covered by a smoke test under Mesa software rendering (`llvmpipe`, via a virtual display
in CI), and the pixel-exact criteria apply to the software renderer.

### Sources and scene
- A1. A binary snapshot file of each version (the committed fixtures of specs 001 to 003)
  loads in `replay` and the frame count, body counts and values match the existing reader.
- A2. Replay across a merge: for the `cold-collapse` output, the id set of frame `k+1` is a
  subset of the id set of frame `k`, trails keep their colour and ids, and no trail
  jumps to another body.
- A3. Camera: projecting a known set of points gives the analytic pixel coordinates within
  1e-9 for perspective and orthographic cameras; the follow mode keeps the target at the
  image centre within 1e-9 px; the fallback to the centre of mass when the followed body
  disappears is tested.
- A4. Auto-framing of a Plummer sphere shows at least 95% of the bodies and no more than
  5 times the area needed (test on `plummer-10k`).
- A5. Picking returns the expected id for synthetic scenes, including overlapping sprites
  (smaller id wins), and none for empty space; it agrees with the renderer's own
  projection (the picked sprite's centre pixel is the one drawn).
- A6. Culling: bodies behind the camera and outside the frustum are not in the scene;
  none inside is dropped (test with 10,000 random bodies against a brute-force check).

### Rendering
- A7. **Software renderer determinism.** The same scene renders to byte-identical images
  for 1, 2 and 4 threads and across two runs; a committed reference image of
  `two-body-circular` (frame 0, 320x180) matches byte for byte. If the reference ever
  needs an update, the diff is reviewed by hand and the reason is written in the commit.
  *Amended in milestone 2:* the reference comparison allows a difference of at most 1 level
  per channel in at most 0.1% of the bytes, because the camera uses `sin` and `cos` from the
  C library, which may round differently on another platform. Determinism across threads and
  runs on one machine stays byte for byte. There are two references: `two-body-circular`
  (frame 0) and a synthetic black hole with stars and trails, both 320x180; set
  `EH_UPDATE_REFERENCE=1` to regenerate them. The reference PNGs match exactly on the
  development machine.
- A8. **Content.** For synthetic scenes the software renderer draws a single sprite
  centred within 0.5 px, with the right radius (the area of the lit disc within 5%), the
  black-hole disc fully black inside `r_s` and bright on the rim, and a trail whose alpha
  decreases monotonically towards the tail.
- A9. **PNG.** The encoder output decodes (checked with a small test decoder or a
  committed reference file) to the same RGBA bytes; the file starts with the PNG magic.
- A10. **Screenshot CLI.** `screenshot` on every shipped scenario's snapshot produces a
  non-blank image of the requested size and exits 0; a missing file, a frame out of range
  and a bad `--size` exit with a nonzero code and a message naming the option.
- A11. **OpenGL smoke test.** Where an OpenGL 3.3 context exists (llvmpipe in CI), the
  viewer renders 60 frames of `figure-eight` offscreen and the read-back image is within
  2 levels per channel of the software renderer outside the glow region, or the test
  skips with a message when no context is available. [calibrate]
  *Measured in milestone 3:* worst difference 2 levels over 60 frames at 320x180, glow
  included (no region excluded), on llvmpipe (LLVM 20.1.2).
  *Measured in milestone 4*, with the half-float framebuffer: worst difference 1 level on
  figure-eight, on a black hole with lensing and trails, on 11,700 crossing trail segments
  and on a 25,000-body level-of-detail scene.

### Performance (measured on the development machine)
- A12. Scene construction for 10,000 bodies with 200-point trails off takes under
  2 ms per frame on average with 4 threads. [calibrate]
  *Measured in milestone 4:* 0.64 ms per frame on `plummer-10k` (9,817 visible). Scene
  construction is serial, so the thread count does not enter.
- A13. The software renderer draws 1,280x720 with 1,000 sprites and trails in under
  100 ms per frame. [calibrate]
  *Measured in milestone 2:* 20 ms per frame with 4 threads (571 visible sprites and 195,000
  trail segments of 200 points each).
- A14. Live hand-off: with a simulation running flat out and a viewer that consumes 30
  frames per second for 10 seconds, the simulation loses no steps (`steps_taken`
  identical to a headless run of the same scenario) and the viewer shows frames in
  strictly increasing step order, none repeated more than once.
  *Measured in milestone 5:* 40.2 million steps in 10 s with 301 frames shown; a headless
  run of the same number of steps ends in bitwise identical positions and velocities.

### Controls, live and quality
- A15. Time controls: pause, step, speed and seek drive a headless `Playback` state
  machine; a table-driven test covers every transition, including seek past the end,
  speed limits and restart.
- A16. Closing during a live run ends the program in under 1 s (N4) and the output files
  of the run are valid up to the last frame written; ThreadSanitizer reports no race in
  the hand-off.
  *Measured in milestone 5:* the viewer exits 0.15 s after a real Escape key press during
  a live run (under Xvfb); ThreadSanitizer reports no race.
- A17. N1 check: the build graph of `eh_core` has no graphics dependency; `EH_BUILD_VIEWER=OFF`
  builds and passes the spec 001 to 003 test suites with the same results as before.
- A18. Scenarios: `solar-system` keeps the orbital periods of the eight planets within
  0.1% of Kepler's third law and the relative energy drift below 1e-8 over 100 years
  [calibrate]; `s2-sgr-a` advances its pericentre per orbit by the R22 formula within 3%
  (measured over 10 orbits from the Runge-Lenz vector, as in spec 003 A3) and conserves the 1PN
  energy as in spec 003 A4 [calibrate].
  *Measured in milestone 6:* `solar-system` drift 6.4e-10, worst mean period 0.064% off
  (Saturn; mean longitude in Jacobi coordinates, Kepler with the mass of the Sun and the
  planets up to that one). `s2-sgr-a` advances 12.159 arcmin per orbit against 12.156 from
  the formula, with a maximum relative 1PN energy drift of 4.0e-5.
- A19. All new tests pass under ASan, UBSan and TSan, the no-allocation tests (N3) cover the
  scene construction and both renderers, and CI builds the viewer on Linux, Windows and macOS.

## 7. Decisions needed from the project owner

Recommendations are marked (R). Each changes the scope materially.

1. **Graphics stack.** (R) OpenGL 3.3 core with GLFW, glad and Dear ImGui. It works on all
   three platforms, on integrated GPUs, under WSL2 and under software rendering, and
   needs few dependencies. Alternatives: Vulkan (more power and more code, needs a
   shader toolchain, hard to test without a GPU); SDL2 instead of GLFW (similar);
   a web viewer reading snapshots (no native dependencies, but a second language and
   toolchain, which conflicts with the C++-only constitution spirit).
2. **Software renderer.** (R) Keep it, as the reference for tests and screenshots: it
   makes the README images reproducible and every rendering criterion checkable
   without a GPU, at the price of drawing the scene twice (a few hundred lines).
   Alternative: only OpenGL, with screenshots by a GL read-back; simpler, but then the
   images depend on the GPU and driver and CI needs a display for every rendering test.
3. **Live and replay.** (R) Both, replay first (milestones 1 to 4) because it is the
   simplest and covers screenshots; live in milestone 5. Alternative: replay only, which
   removes the threading risk but loses the "real-time" of the roadmap.
4. **Black-hole look.** (R) Screen-space artistic effect, with an explicit label. A
   physically based image needs geodesic ray tracing, a project of its own and a
   different kind of validation.
5. **Scenario data.** (R) Mean orbital elements (one named source, ADR 0014), no ephemeris
   files, no moons. Alternative: JPL Horizons vectors for an exact date, which need a
   network step or a large data file and add little to a demonstration.
6. **Dear ImGui.** (R) Use it for the HUD and controls. Alternative: draw the HUD
   ourselves with a bitmap font (no dependency, about 300 lines, no widgets).

## 8. Open questions

- Colour ramp for masses: a documented perceptually uniform ramp (such as the one of the
  `dataviz` guidance used for charts) or a physical stellar-temperature palette. Needs a
  choice in milestone 1; the criteria do not depend on it.
- Whether the viewer should be a subcommand of `event-horizon` instead of a separate
  executable. A separate executable keeps `event-horizon` free of GLFW and ImGui, which is
  why it is recommended.
