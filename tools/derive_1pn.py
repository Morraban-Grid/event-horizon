#!/usr/bin/env python3
"""Derives and cross-checks the 1PN (Einstein-Infeld-Hoffmann) N-body dynamics.

Spec 003, tasks T6 and T7. Needs sympy (`pip install sympy`). It does three things:

1. Starts from the EIH Lagrangian in harmonic coordinates (Landau and Lifshitz, section
   106; Will, "Theory and Experiment in Gravitational Physics"),

       L = sum_a 1/2 m_a v_a^2 + 1/2 sum_{a!=b} G m_a m_b / r_ab
         + 1/c^2 { sum_a 1/8 m_a v_a^4
                   + 1/2 sum_{a!=b} G m_a m_b / r_ab [ 3/2 (v_a^2 + v_b^2) - 7/2 v_a.v_b
                                                      - 1/2 (n_ab.v_a)(n_ab.v_b) ]
                   - 1/2 sum_a sum_{b!=a} sum_{c!=a} G^2 m_a m_b m_c / (r_ab r_ac) }

   and derives the 1PN acceleration correction A_i (a_i = a_N,i + A_i / c^2) from the
   Euler-Lagrange equations, substituting the Newtonian accelerations on the right-hand
   side (consistent to 1PN), plus the conserved 1PN energy E1 and momentum P1.
2. Checks that the EIH acceleration written in the form implemented in
   src/physics/post_newtonian.cpp (Will's form) reproduces A_i for random 3 and 4-body
   states, and Blanchet's closed two-body formula (Living Reviews in Relativity 17, 2014,
   two-body 1PN equation of motion) for two bodies.
3. Prints test vectors as a C++ header (tests/pn_reference.hpp) when run with --emit.

Usage: python3 tools/derive_1pn.py [--emit]
"""
import random
import sys

import sympy as sp

G = 1.0


def build(n):
    """Symbolic positions, velocities, masses and L1 for n bodies."""
    x = [[sp.Symbol(f"x{i}{a}") for a in range(3)] for i in range(n)]
    v = [[sp.Symbol(f"v{i}{a}") for a in range(3)] for i in range(n)]
    m = [sp.Symbol(f"m{i}", positive=True) for i in range(n)]
    g = sp.Symbol("g", positive=True)
    dot = lambda p, q: sum(p[a] * q[a] for a in range(3))
    sub = lambda p, q: [p[a] - q[a] for a in range(3)]
    r = {}
    for a in range(n):
        for b in range(n):
            if a != b:
                d = sub(x[a], x[b])
                r[a, b] = sp.sqrt(dot(d, d))
    L1 = sum(sp.Rational(1, 8) * m[a] * dot(v[a], v[a]) ** 2 for a in range(n))
    for a in range(n):
        for b in range(n):
            if a == b:
                continue
            nvec = [c / r[a, b] for c in sub(x[a], x[b])]
            br = (sp.Rational(3, 2) * (dot(v[a], v[a]) + dot(v[b], v[b]))
                  - sp.Rational(7, 2) * dot(v[a], v[b])
                  - sp.Rational(1, 2) * dot(nvec, v[a]) * dot(nvec, v[b]))
            L1 += sp.Rational(1, 2) * g * m[a] * m[b] / r[a, b] * br
    for a in range(n):
        for b in range(n):
            for c in range(n):
                if b != a and c != a:
                    L1 -= sp.Rational(1, 2) * g**2 * m[a] * m[b] * m[c] / (r[a, b] * r[a, c])
    return x, v, m, g, L1, dot, sub


def derive(n):
    x, v, m, g, L1, dot, sub = build(n)
    # Newtonian accelerations a_N,k
    aN = []
    for k in range(n):
        acc = [0, 0, 0]
        for j in range(n):
            if j != k:
                d = sub(x[j], x[k])
                rr = sp.sqrt(dot(d, d))
                for a in range(3):
                    acc[a] += g * m[j] * d[a] / rr**3
        aN.append(acc)
    A = []
    for i in range(n):
        Ai = []
        for al in range(3):
            P = sp.diff(L1, v[i][al])
            dPdt = sum(sp.diff(P, x[k][be]) * v[k][be] + sp.diff(P, v[k][be]) * aN[k][be]
                       for k in range(n) for be in range(3))
            Ai.append((sp.diff(L1, x[i][al]) - dPdt) / m[i])
        A.append(Ai)
    E1 = sum(v[i][a] * sp.diff(L1, v[i][a]) for i in range(n) for a in range(3)) - L1
    P1 = [sum(sp.diff(L1, v[i][a]) for i in range(n)) for a in range(3)]
    syms = [s for i in range(n) for s in x[i] + v[i]] + m + [g]
    return syms, A, E1, P1


# ---- the form implemented in C++ (Will's EIH form), plain floating point ----

def norm2(p):
    return sum(c * c for c in p)


def dotp(p, q):
    return sum(a * b for a, b in zip(p, q))


def eih_A(X, V, M, i):
    """1PN coefficient A_i (the part multiplying 1/c^2) in the EIH form."""
    n = len(M)
    sub = lambda p, q: [a - b for a, b in zip(p, q)]

    def newt(k):
        a = [0.0] * 3
        for j in range(n):
            if j != k:
                d = sub(X[j], X[k])
                rr = norm2(d) ** 0.5
                for c in range(3):
                    a[c] += G * M[j] * d[c] / rr**3
        return a

    def phi(k):
        return sum(G * M[j] / norm2(sub(X[k], X[j])) ** 0.5 for j in range(n) if j != k)

    out = [0.0] * 3
    for j in range(n):
        if j == i:
            continue
        d = sub(X[i], X[j])
        r = norm2(d) ** 0.5
        nv = [c / r for c in d]
        vij = sub(V[i], V[j])
        aj = newt(j)
        bracket = (-4.0 * phi(i) - phi(j) + norm2(V[i]) + 2.0 * norm2(V[j]) - 4.0 * dotp(V[i], V[j])
                   - 1.5 * dotp(nv, V[j]) ** 2 - 0.5 * dotp(d, aj))
        radial = -G * M[j] / r**2 * bracket
        along = G * M[j] / r**2 * dotp(nv, [4 * a - 3 * b for a, b in zip(V[i], V[j])])
        for c in range(3):
            out[c] += radial * nv[c] + along * vij[c] + 3.5 * G * M[j] * aj[c] / r
    return out


def blanchet_two_body_A(X, V, M, i):
    """Blanchet (LRR 2014) 1PN two-body acceleration of body 1, coefficient of 1/c^2.
    Body 2's value follows by exchanging the labels."""
    a, b = (0, 1) if i == 0 else (1, 0)
    d = [p - q for p, q in zip(X[a], X[b])]
    r = norm2(d) ** 0.5
    nv = [c / r for c in d]
    va, vb = V[a], V[b]
    vab = [p - q for p, q in zip(va, vb)]
    m1, m2 = M[a], M[b]
    radial = (5 * G**2 * m1 * m2 / r**3 + 4 * G**2 * m2**2 / r**3
              + G * m2 / r**2 * (1.5 * dotp(nv, vb) ** 2 - norm2(va) + 4 * dotp(va, vb) - 2 * norm2(vb)))
    along = G * m2 / r**2 * (4 * dotp(nv, va) - 3 * dotp(nv, vb))
    return [radial * nv[c] + along * vab[c] for c in range(3)]


def random_state(n, rng):
    X = [[rng.uniform(-2, 2) for _ in range(3)] for _ in range(n)]
    V = [[rng.uniform(-1, 1) for _ in range(3)] for _ in range(n)]
    M = [rng.uniform(0.2, 3.0) for _ in range(n)]
    return X, V, M


def main():
    rng = random.Random(12345)
    emit = "--emit" in sys.argv
    reference = []
    worst = 0.0
    for n in (2, 3, 4):
        syms, A, E1, P1 = derive(n)
        A_f = sp.lambdify(syms, A, "math")
        E_f = sp.lambdify(syms, E1, "math")
        P_f = sp.lambdify(syms, P1, "math")
        for trial in range(3):
            X, V, M = random_state(n, rng)
            vals = [c for i in range(n) for c in X[i] + V[i]] + M + [G]
            A_ref = A_f(*vals)
            for i in range(n):
                mine = eih_A(X, V, M, i)
                scale = max(abs(c) for c in A_ref[i]) + 1e-300
                err = max(abs(p - q) for p, q in zip(mine, A_ref[i])) / scale
                worst = max(worst, err)
                if err > 1e-10:
                    print(f"MISMATCH n={n} trial={trial} body={i}: {mine} vs {A_ref[i]}")
                if n == 2:
                    bl = blanchet_two_body_A(X, V, M, i)
                    err_b = max(abs(p - q) for p, q in zip(bl, A_ref[i])) / scale
                    worst = max(worst, err_b)
                    if err_b > 1e-10:
                        print(f"BLANCHET MISMATCH trial={trial} body={i}: {bl} vs {A_ref[i]}")
            if trial == 0 and n in (3, 4):
                reference.append((n, X, V, M, A_ref, E_f(*vals), P_f(*vals)))
    print(f"largest relative difference between the three derivations: {worst:.3e}")
    if worst > 1e-10:
        sys.exit(1)

    if emit:
        out = ["// Generated by tools/derive_1pn.py --emit. Do not edit.",
               "// Reference values for the 1PN correction (coefficient of 1/c^2, G = 1) derived",
               "// symbolically from the EIH Lagrangian, and for the 1PN energy and momentum terms.",
               "#pragma once", "", "#include <array>", "#include <vector>", "",
               "namespace eh::testing {", "",
               "struct PnReference {", "    std::vector<std::array<double, 3>> x, v;",
               "    std::vector<double> m;", "    std::vector<std::array<double, 3>> correction;",
               "    double energy_term;                 // E1: the 1/c^2 term of the energy",
               "    std::array<double, 3> momentum_term;  // P1: the 1/c^2 term of the momentum", "};", "",
               "inline std::vector<PnReference> pn_references() {", "    std::vector<PnReference> r;"]
        fmt = lambda a: "{" + ", ".join(repr(float(c)) for c in a) + "}"
        for n, X, V, M, A_ref, E1v, P1v in reference:
            out.append("    r.push_back({")
            out.append("        {" + ", ".join(fmt(c) for c in X) + "},")
            out.append("        {" + ", ".join(fmt(c) for c in V) + "},")
            out.append("        {" + ", ".join(repr(float(c)) for c in M) + "},")
            out.append("        {" + ", ".join(fmt(c) for c in A_ref) + "},")
            out.append(f"        {float(E1v)!r}, {fmt(P1v)}}});")
        out += ["    return r;", "}", "", "}  // namespace eh::testing", ""]
        open("tests/pn_reference.hpp", "w").write("\n".join(out))
        print("wrote tests/pn_reference.hpp")


if __name__ == "__main__":
    main()
