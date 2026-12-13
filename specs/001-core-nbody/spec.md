# 001 - Core N-body simulation (v0.1)

Status: Draft

## Summary

A headless library and CLI that advances a set of gravitating point bodies in
time and writes their state to disk.

## Requirements

- R1. Bodies have mass, position and velocity (3D, `double`), stored as
  Structure of Arrays.
- R2. Newtonian gravity with configurable softening length.
- R3. Symplectic integrators: Leapfrog and Velocity Verlet, selectable at
  configuration time.
- R4. The pairwise force loop is parallelized (OpenMP); results must not depend
  on thread count beyond a documented floating-point tolerance.
- R5. Output of snapshots to CSV and a compact binary format at a configurable
  interval.
- R6. Diagnostics: total energy, linear momentum and angular momentum per step.

## Acceptance criteria

- A1. Two-body circular orbit: relative energy drift < 1e-6 after 1000 orbits.
- A2. Chenciner-Montgomery figure-eight orbit stays periodic over 100 periods.
- A3. N = 10,000 bodies: speedup >= 5x with 8 threads versus 1 thread.
- A4. The test suite passes under ASan, UBSan and TSan.

## Out of scope

Rendering, relativistic effects, collisions, Barnes-Hut (planned for later specs).

## Open questions

- Bitwise reproducibility across thread counts: required or only tolerance-based?
