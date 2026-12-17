# 004 - Tasks

Legend: [ ] todo, [x] done. Each task lists the spec items it satisfies.

## Milestone 1: Scene and camera
- [x] T1. `eh_view` library, `EH_BUILD_VIEWER` option (viewer OFF without a network), N1 check. (R19, N1, N7, A17)
- [x] T2. `FrameSource` concept and `ReplaySource` over the existing reader; merges and ids. (R1, R3, A1, A2; trails keep their ids across merges: see test "Trails keep the last N points per body and follow ids")
- [x] T3. Camera: orbit, zoom, pan, perspective and orthographic, follow targets. (R4, A3)
- [x] T4. Scene: culling, sprites, mass colour ramp (decide the palette, section 8), kinds. (R6, A6)
- [x] T5. Auto-framing and picking. (R5, R12, A4, A5)
- [x] T6. `Playback` state machine. (R10, A15)

## Milestone 2: Software renderer and screenshots
- [x] T7. `Image`, rasteriser for discs with anti-aliasing, additive glow, deterministic. (R15, A7, A8)
- [x] T8. Trails (`TrailStore`) and the trail renderer. (R7, A8)
- [x] T9. Black-hole look and lensing offsets; decided: 1 level of tolerance against the reference, byte-exact across threads. (R8, A8)
- [x] T10. PNG writer with the vendored encoder. (R17, A9)
- [x] T11. `event-horizon-view screenshot`, option validation, committed reference image, no-allocation and speed tests. (R16, A7, A10, A13, N3)

## Milestone 3: Interactive viewer
- [x] T12. GLFW window, glad, context creation, resize and high DPI, graceful absence. (R14, R18)
- [x] T13. GL sprite renderer (instanced) fed by the scene arrays. (R14)
- [x] T14. ImGui HUD, help overlay, selection panel. (R11, R12, R13)
- [x] T15. Controls: camera mouse and keys, playback, seek, save screenshot. (R10, R13, R16)
- [x] T16. `replay` command; OpenGL smoke test under llvmpipe. (R1, A11)

## Milestone 4: Trails, black-hole look and level of detail in GL
- [x] T17. GL trails. (R7, R14)
- [x] T18. GL black-hole effect with parity against the software renderer. (R8, A11)
- [x] T19. Level of detail for large N; scene timing at 10,000 bodies. (R9, A12)

## Milestone 5: Live mode
- [x] T20. Triple-buffer hand-off with latest-wins policy; unit and stress tests. (R2, N2, A14)
- [x] T21. `LiveSource` over the run driver (`on_state` hook, no change to physics). (R2, R3)
- [x] T22. `run` command, `--pause-sim`, clean shutdown under 1 s. (R2, R10, N4, A16)
- [x] T23. TSan coverage of the hand-off and the viewer threads. (N6, A16)

## Milestone 6: Scenarios, docs and CI
- [ ] T24. `tools/solar_system.py` and the `solar-system` scenario; ADR 0014 (source of the elements). (R21, A18)
- [ ] T25. `tools/s2_scenario.py` and the `s2-sgr-a` scenario; precession test. (R22, A18)
- [ ] T26. CI: viewer build on three platforms, llvmpipe smoke test, sanitizers. (N5, N6, A19)
- [ ] T27. README: viewer usage, key bindings, scenarios table; ADRs 0013 (software renderer), 0015 (graphics stack); spec amendments with measured values. (R13, R23, all)
- [ ] T28. **README screenshots** of planets, stars and black holes (spec 003 FINAL reminder, requested by the project owner): generate them with `screenshot`, commit the PNGs under `docs/images/` and show them in the README.

## Project-wide reminder
- [ ] FINAL. Check that T28 is done before closing this spec.
