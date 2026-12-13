# ADR 0002: Determinism policy

Status: Accepted

## Context
Parallel reductions change floating-point summation order, so results can
differ between thread counts.

## Decision
Results are bitwise reproducible for a fixed thread count and seed. Across
thread counts they must match within a documented tolerance.

## Consequences
Tests compare energies across thread counts with tolerances. Accelerations turned
out to be bitwise identical for any thread count (see ADR 0004), and tests assert
exact equality for them.
