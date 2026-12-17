# 001 - Tasks

Legend: [ ] todo, [x] done. Each task lists the spec items it satisfies.

## Milestone 1: Core types
- [x] T1. `Vec3` and basic math helpers. (R1)
- [x] T2. `Bodies` SoA container with validation. (R1, N5, A8)
- [x] T3. Error types and result reporting. (N5)

## Milestone 2: Gravity
- [x] T4. Serial softened gravity kernel. (R2)
- [x] T5. Test: two-body acceleration against the analytic value. (R2)

## Milestone 3: Integrators and diagnostics
- [x] T6. Leapfrog integrator. (R3)
- [x] T7. Velocity Verlet integrator. (R3)
- [x] T8. Diagnostics: energies, momenta, drift. (R6)
- [x] T9. Test: circular orbit drift and Kepler period. (A1, A2)

## Milestone 4: Parallelism
- [x] T10. OpenMP kernel with serial fallback. (R4)
- [x] T11. Test: results across 1/2/4/8 threads within tolerance. (N1)
- [x] T12. Test: bitwise reproducibility at fixed thread count. (N1)

## Milestone 5: I/O
- [x] T13. TOML scenario loader with validation. (R7, N5)
- [x] T14. CSV snapshot writer. (R5)
- [x] T15. Binary snapshot writer and reader. (R5, A7)
- [x] T16. Async writer thread with bounded SPSC queue. (R5, N4)

## Milestone 6: CLI and scenarios
- [x] T17. CLI (`run`, `--threads`, `--out`, `--version`). (R8)
- [x] T18. Scenarios: two-body, figure-eight, random cluster. (R10)
- [x] T19. Test: figure-eight periodicity, momentum conservation. (A3, A4)

## Milestone 7: Quality
- [x] T20. Strong-scaling benchmark. (A5; 8-thread target still unverified, see spec)
- [x] T21. CI jobs for ASan, UBSan, TSan. (A6, N3)
- [x] T22. Document usage in README and finalize ADRs.

## Project-wide reminder
- [x] FINAL. After v0.4 (renderer), add screenshots of planets, stars and black
  holes to README.md. Requested explicitly by the project owner; do not skip.
