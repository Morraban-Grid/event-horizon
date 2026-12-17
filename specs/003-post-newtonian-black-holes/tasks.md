# 003 - Tasks

Legend: [ ] todo, [x] done. Each task lists the spec items it satisfies.

## Milestone 1: Foundation
- [x] T1. `Bodies::kind` array, carried through merges, compaction and validation. (R8, R10)
- [x] T2. Scenario keys `speed_of_light` and `black_hole`, with cross-validation and messages. (R1, R4, R7, R8, A14)
- [x] T3. Snapshot format v3 (writer), v1 and v2 readers kept, CSV `kind` column. (R13, A13)
- [x] T4. `IntegratorKind::PnVerlet` and driver plumbing (the scenario parses; the driver reports "not implemented" until T11). (R6)
- [x] T5. Test: all v0.1 and v0.2 behaviour unchanged without `speed_of_light`. (N5, A15)

## Milestone 2: Post-Newtonian force
- [x] T6. Derive the EIH terms; record them in the ADR with the reference equations. (R2)
- [x] T7. Derive the 1PN energy and momentum from the Lagrangian (script under `tools/`). (R12, A4)
- [x] T8. `PostNewtonianForce` kernel, two passes, parallel and deterministic. (R2, R3, R5)
- [x] T9. Tests: Newtonian limit, two-body closed form, thread independence. (A1, A2, A5)
- [x] T10. No-allocation test for the kernel. (N3, A16)

## Milestone 3: Integrator and conservation
- [x] T11. `PnVerlet` with implicit velocity update and iteration limit. (R6, A8)
- [x] T12. Order test and `c -> infinity` equivalence with Velocity Verlet. (A6, A7)
- [x] T13. 1PN energy and momentum in diagnostics; drift on 1PN energy plus `lost_energy`. (R12)
- [x] T14. Perihelion precession test with the Runge-Lenz vector. (A3)
- [x] T15. 1PN conservation over 100 orbits; calibrate thresholds. (A4)

## Milestone 4: Black holes
- [x] T16. Horizon radius `r_s` from mass and `c`, exact to 1 ulp. (R8, A9)
- [x] T17. Black-hole merge rule in `CollisionSystem`. (R9, R10, A10)
- [x] T18. Diagnostics `d / r_s` and `v / c`; CLI warning at the R11 thresholds. (R11, A12)
- [x] T19. Accretion determinism across thread counts. (A11, N1)
- [x] T20. Radial infall test: absorption, conservation, id and radius of the survivor. (A10)

## Milestone 5: Scenarios, docs and CI
- [x] T21. Scenarios `perihelion-precession` and `black-hole-accretion`. (R14)
- [x] T22. Sanitizer and allocation coverage for the new code. (A16, N2, N3)
- [x] T23. README, ADRs 0010 to 0012, spec amendments with measured values. (all)
- [x] T24. Decide whether `speed_of_light` gets a default (section 8) and record it. (R1)

## Amendment: 1PN merge bookkeeping
- [x] T25. `lost_energy` measured with the 1PN energy in 1PN runs, with a regression test;
  correct the explanation of the accretion energy drift in ADR 0012 and the scenario. (R12, A17)

## Project-wide reminder
- [x] FINAL. After v0.4 (renderer), add screenshots of planets, stars and black
  holes to README.md. Requested explicitly by the project owner; do not skip.
