# 002 - Tasks

Legend: [ ] todo, [x] done. Each task lists the spec items it satisfies.
Tests accompany every task; they are not listed separately unless they are a
task of their own.

## Milestone 1: Foundation (no behaviour change)
- [x] T1. `Bodies`: stable `id` and `radius` arrays, validation. (R11, R14)
- [x] T2. `ForceModel` and `JerkForceModel` concepts; `DirectForce` wrapping the v0.1 kernel. (R1)
- [x] T3. Refactor Leapfrog and Velocity Verlet to take a force model; update driver and all tests. (R1, A18)
- [x] T4. Test: the full v0.1 suite passes unchanged in behaviour. (A18)

## Milestone 2: Barnes-Hut
- [x] T5. Octree node storage (SoA, reusable) and serial build with depth limit. (R2)
- [x] T6. Monopole traversal with Plummer softening and opening criterion. (R3)
- [x] T7. `BarnesHutForce` model. (R1, R3)
- [x] T8. Tests: `theta = 0` equals direct, error versus theta, coincident bodies. (A1, A2)
- [x] T9. Test: momentum behaviour of Barnes-Hut. (A6)

## Milestone 3: Parallel build and performance
- [x] T10. Parallel Morton keys and deterministic parallel sort. (R4)
- [x] T11. Parallel subtree build with serial-reference equivalence test. (R4, A3)
- [x] T12. Parallel traversal, bitwise equality across 1/2/4/8 threads. (R4, A3, N1)
- [x] T13. No-allocation tests for build and traversal. (N3, A19)
- [x] T14. Benchmarks and scaling report; calibrate A2, A4, A5, A6 and amend the spec with measured values. (A4, A5)

## Milestone 4: Integrators and adaptive stepping
- [x] T15. Yoshida4 integrator. (R6)
- [x] T16. Direct jerk kernel (parallel, bitwise thread-independent). (R7)
- [x] T17. Hermite4 fixed-step integrator. (R7)
- [x] T18. Aarseth criterion, adaptive stepper, clipping to output times. (R8, R9, A10)
- [x] T19. Tests: convergence orders, Yoshida versus Verlet drift. (A7, A8)
- [x] T20. Test: eccentric Kepler orbit with adaptive Hermite. (A9)
- [x] T21. Rejection of `hermite4` with `barnes_hut`: compile-time at library level (done); the scenario-level message moves to T28. (R7, A11)

## Milestone 5: Collisions
- [ ] T22. Parallel pair detection (direct and octree query) into reusable buffers. (R12, N1)
- [ ] T23. Deterministic merge resolution, ordering and survivor rules. (R13, R14)
- [ ] T24. Stable in-place compaction and integrator cache reset. (R14)
- [ ] T25. Energy bookkeeping, `lost_energy`. (R16)
- [ ] T26. Close-encounter step limiter for the direct model. (R15, A16)
- [ ] T27. Tests: head-on merger, conservation, three-body overlap. (A12, A13, A14)

## Milestone 6: I/O and driver
- [ ] T28. Scenario keys, cross-validation and error messages, including the runtime error for `hermite4` with `barnes_hut` naming both. (R5, R7, R9, R17, A11, N4)
- [ ] T29. Binary format v2, v1 reader, committed v1 fixture, CSV stable ids. (R19, A17)
- [ ] T30. Driver: `end_time`, time-based output, `diagnostics_interval`, collisions stage. (R9, R18)
- [ ] T31. CLI: options, large-N diagnostics warning. (R18)

## Milestone 7: Scenarios, docs and CI
- [ ] T32. Scenarios: `plummer-10k`, `eccentric-kepler`, `cold-collapse`. (R20)
- [ ] T33. Cold-collapse determinism and energy test. (A15)
- [ ] T34. Extend sanitizer CI coverage and no-allocation tests to new code. (A19, N2, N3)
- [ ] T35. README, ADRs 0007 to 0009 finalized, spec amendments with measured values.

## Project-wide reminder
- [ ] FINAL. After v0.4 (renderer), add screenshots of planets, stars and black
  holes to README.md. Requested explicitly by the project owner; do not skip.
