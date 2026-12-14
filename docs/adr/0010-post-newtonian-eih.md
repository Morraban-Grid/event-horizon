# ADR 0010: 1PN gravity with the EIH equations

Status: Accepted (spec 003, milestone 2)

## Context
Spec 003 adds first-order post-Newtonian (1PN) gravity. The equations of motion
are long and error-prone to transcribe, so the choice of form and how it is
verified matters more than the code.

## Decision
- Use the Einstein-Infeld-Hoffmann (EIH) N-body acceleration in harmonic
  coordinates, in the form of Will (and Wikipedia's "EIH equations"):
  `a_i = a_N,i + A_i / c^2`, where `A_i` depends on positions, velocities and the
  Newtonian accelerations `a_j` of the other bodies (documented in
  `src/physics/post_newtonian.hpp`). The Newtonian accelerations on the right-hand
  side are the usual 1PN substitution; the error is of order `1/c^4`.
- Two passes per evaluation: Newtonian accelerations and potentials `Phi_i`, then
  the correction. One thread owns each body and sums over `j` in a fixed order, so
  the result is bitwise identical for any thread count.
- Softening replaces every separation `r` by `sqrt(r^2 + eps^2)`, in the Newtonian
  part and in the corrections. It is a numerical regulariser, not physics; with
  `eps = 0` the kernel is exact EIH.
- The conserved 1PN energy and momentum are the `1/c^2` terms of the Noether
  quantities of the EIH Lagrangian (`compute_post_newtonian_terms`).

## Verification (three independent routes)
`tools/derive_1pn.py` (needs sympy):
1. derives `A_i`, `E_1` and `P_1` symbolically from the EIH Lagrangian by
   Euler-Lagrange, for 2, 3 and 4 bodies;
2. evaluates the Will form used by the kernel and checks it against (1);
3. evaluates Blanchet's closed two-body 1PN formula (Living Reviews 2014) and
   checks it against (1).
The three agree to 1.7e-15. The script writes `tests/pn_reference.hpp`; the C++ tests
compare the kernel with those golden values (12 digits), with an independently
written Blanchet formula, and with the Newtonian kernel at `c = 1e12` (1e-15).
A mutation check changed each of the eight terms of the kernel in turn
(coefficients of `Phi_i`, `Phi_j`, `v_j^2`, `v_i.v_j`, `(n.v_j)^2`, `r.a_j`, the
velocity-direction term and the `a_j` term); every change made the tests fail.

## Consequences
- 1PN is valid for `v << c` and `r >> G M / c^2`. The program must say so when a run
  leaves that regime (spec 003 R11); that comes with the black-hole milestone.
- The EIH acceleration is not pairwise antisymmetric (it contains `a_j` terms), so
  momentum conservation holds only for the 1PN momentum `P_0 + P_1 / c^2`, and only to
  order `1/c^4` with this substitution. Milestone 3 measures how well.
- The kernel is O(N^2); no tree version (spec 003 non-goal).
