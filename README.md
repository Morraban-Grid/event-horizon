# Event Horizon

A headless-first simulator of orbits, planets, stars and black holes, written in
modern C++20 with concurrent and parallel computing at its core.

> Status: **pre-alpha**. The project follows spec-driven development: every
> feature starts as a specification under [`specs/`](specs/).

## Goals

- N-body gravitational simulation with symplectic integrators.
- Post-Newtonian (1PN/2PN) corrections for compact objects and black holes.
- Barnes-Hut octree, multithreading (`std::jthread`, OpenMP) and SIMD.
- Reproducible scenarios, measurable accuracy and performance targets.
- Supported platforms: Linux, Windows and macOS.

## Roadmap

| Version | Scope |
|---------|-------|
| v0.1 | Point bodies, Velocity Verlet/Leapfrog, softened gravity, CSV/binary output, energy and angular momentum checks |
| v0.2 | Barnes-Hut, higher-order/adaptive integrators, collisions and mergers |
| v0.3 | Post-Newtonian black holes, Schwarzschild radius, event horizon, accretion |
| v0.4 | Real-time visualization and scenario files (Solar System, S2 around Sgr A*) |

## Build

```sh
cmake --preset default
cmake --build --preset default
ctest --preset default
```

## Repository layout

```
specs/       Specifications (source of truth): constitution, feature specs
docs/adr/    Architecture decision records
src/         Library and application code
tests/       Unit and validation tests
benchmarks/  Performance benchmarks
scenarios/   Example simulation inputs
```

## License

[MIT](LICENSE)
