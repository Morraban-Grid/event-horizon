# ADR 0002: Determinism policy

Status: Accepted

## Context
Parallel reductions change floating-point summation order, so results can
differ between thread counts.

## Decision
Results are bitwise reproducible for a fixed thread count and seed. Across
thread counts they must match within a documented tolerance.

## Consequences
Tests compare across thread counts with tolerances, not exact equality.
