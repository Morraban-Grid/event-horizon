# ADR 0003: Natural units

Status: Accepted

## Context
Astronomical quantities span many orders of magnitude, hurting numerical
conditioning in SI units.

## Decision
The core works in natural units with G = 1. Conversions to physical units
happen at the I/O boundary.

## Consequences
Scenarios define their own length, mass and time scales.
