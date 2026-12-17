# ADR 0015: OpenGL 3.3, GLFW, glad and Dear ImGui, in an optional target

Status: Accepted (spec 004, milestones 3 and 5)

## Context
The viewer needs a window, input, a few instanced draws and a small HUD, on Linux (including
WSLg), Windows and macOS. The simulator must keep building where none of that exists.

## Decision
- OpenGL 3.3 core (the newest version that is easy to get everywhere, macOS and llvmpipe
  included), GLFW 3.4 for windows and input, a generated glad loader committed to the
  repository, Dear ImGui 1.91.5 for the HUD. Archives are pinned by SHA-256 (ADR 0006).
- Graphics code lives only in `eh_view_gl`. `eh_core` and `eh_view` link none of it, which
  CMake and a test check. If a dependency is missing, configuration prints why and builds
  everything else.
- The viewer is a separate executable, so `event-horizon` stays headless.
- Live mode runs the simulation on its own thread and hands frames over through a lock-free
  triple buffer. The core only offers an optional observer callback.

## Consequences
- On Linux, building the window needs the X11 development headers (`xorg-dev`). GLFW is built
  for X11 only; Wayland sessions use XWayland.
- OpenGL is deprecated on macOS. If it is removed, only `eh_view_gl` has to be replaced.
