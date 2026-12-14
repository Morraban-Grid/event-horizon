# ADR 0012: Black holes as absorbing spheres, and no default speed of light

Status: Accepted (spec 003, milestones 4 and 5)

## Context
The project is named for the event horizon, but the dynamics are 1PN in harmonic
coordinates, which cannot describe a strong-field region. We want a visible,
checkable black-hole feature without claiming exact general relativity.

## Decision
- A black hole is a body with `kind = 1` and radius `r_s = 2 G M / c^2`, computed with
  error-free products so it is within 1 ulp (`horizon_radius`).
- Accretion reuses the collision machinery of spec 002: overlap at `r_s + radius`,
  merges processed serially in `(id_a, id_b)` order, so results are bitwise identical
  for any thread count. The black hole always survives and keeps its id (the heavier of
  two black holes if both); mass, momentum and centre of mass are conserved; the new
  radius is `2 G M_total / c^2` (linear in mass, unlike the volume-conserving radius of
  ordinary bodies).
- A body of radius 0 never collides, also not with a black hole. It is not absorbed.
  Giving test particles a tiny radius is the way to absorb them.
- `lost_energy` keeps the Newtonian bookkeeping of spec 002 in 1PN runs. The energy drift
  of accretion runs is therefore only indicative.
- Validity: diagnostics report `d / r_s` and `v / c`; the CLI warns after the run when
  `d / r_s < 10` or `v / c > 0.3`. It is a warning, not an error.
- `speed_of_light` has no default and must always be explicit (spec 003 section 8,
  question 2): units are chosen by the user, and a silent default would make results
  depend on a hidden number.

## Consequences
- Results near the horizon are qualitative. The README and the validity warning say so.
- The warning is printed once at the end of the run, not at the moment of crossing.
- No frame dragging, spin, light bending or gravitational radiation (2.5PN is a separate
  future spec).
