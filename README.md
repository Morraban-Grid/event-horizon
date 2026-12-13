# Event Horizon

A headless-first simulator of orbits, planets, stars and black holes, written in
modern C++20 with concurrent and parallel computing at its core.

> Status: **v0.1 (core N-body)**. The project follows spec-driven development:
> every feature starts as a specification under [`specs/`](specs/).

## Features (v0.1)

- Newtonian N-body gravity with Plummer softening, in natural units (G = 1).
- Symplectic integrators: Leapfrog (kick-drift-kick) and Velocity Verlet.
- OpenMP-parallel force and energy computation with a serial fallback.
- Results are **bitwise identical for any thread count** (accelerations) and
  bitwise reproducible for a fixed thread count (energies).
- Scenario files in TOML, CSV and compact binary output, written by a
  dedicated thread so disk I/O never stalls the physics loop.
- Per-step diagnostics: energies, linear and angular momentum, energy drift.
- Validated against analytic solutions (Kepler orbits, figure-eight orbit)
  and tested under AddressSanitizer, UndefinedBehaviorSanitizer and
  ThreadSanitizer.

## Roadmap

| Version | Scope | State |
|---------|-------|-------|
| v0.1 | Point bodies, Velocity Verlet/Leapfrog, softened gravity, CSV/binary output, diagnostics | done |
| v0.2 | Barnes-Hut, higher-order/adaptive integrators, collisions and mergers | [spec 002](specs/002-scale-and-collisions/spec.md) in review |
| v0.3 | Post-Newtonian black holes, Schwarzschild radius, event horizon, accretion | planned |
| v0.4 | Real-time visualization and more scenarios (Solar System, S2 around Sgr A*) | planned |

## Build

Requirements: CMake 3.24+, a C++20 compiler (GCC 11+, Clang 14+, MSVC 19.30+)
and network access on the first configure (dependencies are fetched with
CMake `FetchContent`). OpenMP is optional.

```sh
cmake --preset default
cmake --build --preset default
ctest --preset default
```

Other presets: `serial` (no OpenMP), `asan` (AddressSanitizer + UBSan), `tsan`
(ThreadSanitizer) and `bench` (benchmarks). On Linux kernels with high ASLR
entropy ThreadSanitizer needs `sudo sysctl vm.mmap_rnd_bits=28`, or run the
tests with `setarch "$(uname -m)" -R ctest --preset tsan`.

## Usage

```sh
# Run a scenario (outputs go to ./output by default)
build/default/src/event-horizon run scenarios/figure-eight.toml --threads 4 --out out/figure-eight

# Generate a seeded random star cluster scenario and run it
build/default/src/event-horizon generate-cluster --bodies 1000 --seed 7 --out cluster.toml
build/default/src/event-horizon run cluster.toml
```

`run` options: `--threads N` (0 = OpenMP default), `--out DIR`,
`--format csv|binary|both`.

### Scenario files

```toml
name = "two-body"

[simulation]
integrator = "velocity_verlet"   # or "leapfrog"
dt = 0.01
steps = 1000
output_interval = 10             # snapshot every 10 steps (default 1)
softening = 0.0                  # default 0
G = 1.0                          # default 1
threads = 0                      # default 0 (OpenMP default)

[[body]]
mass = 1000.0
position = [0.0, 0.0, 0.0]
velocity = [0.0, 0.0, 0.0]       # optional, default at rest
```

Unknown keys are rejected so typos are never silently ignored. Shipped
scenarios live in [`scenarios/`](scenarios/): `two-body-circular`,
`figure-eight` and `random-cluster`.

### Output files

| File | Content |
|------|---------|
| `diagnostics.csv` | One row per step: kinetic, potential and total energy, relative energy drift, linear and angular momentum |
| `snapshots.csv` | Long format, one row per body per snapshot: `step,time,id,mass,x,y,z,vx,vy,vz` |
| `snapshots.ehs` | Same frames in a compact little-endian binary format (layout documented in [`src/io/binary_snapshot.hpp`](src/io/binary_snapshot.hpp)) |

## Performance

Strong scaling of the force kernel (`eh_scaling`, 10,000 bodies, Intel Core
i7-13620H exposed as 4 threads under WSL2):

| Threads | Time | Speedup | Efficiency |
|---------|------|---------|------------|
| 1 | 241.6 ms | 1.00 | 100% |
| 2 | 123.0 ms | 1.96 | 98% |
| 4 | 63.4 ms | 3.81 | 95% |

Barnes-Hut tree gravity (`eh_scaling 100000 3 barnes_hut`, theta = 0.5,
100,000 bodies, same machine):

| Threads | Force evaluation (tree build included) | Speedup | Efficiency |
|---------|----------------------------------------|---------|------------|
| 1 | 529 ms | 1.00 | 100% |
| 2 | 264 ms | 2.00 | 100% |
| 4 | 142 ms | 3.72 | 93% |

On one thread the tree is 45x faster than the direct sum at 100,000 bodies
(0.57 s against 25.6 s per force evaluation); run `eh_scaling 2 3 compare` to
see the crossover.

Run it yourself:

```sh
cmake --preset bench && cmake --build --preset bench
build/bench/benchmarks/eh_scaling 10000
build/bench/benchmarks/eh_bench
```

## Repository layout

```
specs/       Specifications (source of truth): constitution, feature specs, plans, tasks
docs/adr/    Architecture decision records
src/core/    Vec3, Bodies (SoA), errors, threading helpers, lock-free SPSC queue
src/physics/ Gravity, integrators, diagnostics
src/io/      Scenarios (TOML), CSV and binary snapshots, async writer, cluster generator
src/sim/     Simulation driver
src/app/     Command-line interface
tests/       Unit, validation and end-to-end tests (Catch2)
benchmarks/  Google Benchmark micro-benchmarks and the scaling report
scenarios/   Ready-to-run scenario files
```

## Contributing

Read the [constitution](specs/000-constitution/constitution.md) first. Every
change starts from a spec in [`specs/`](specs/); code, comments, documentation
and commit messages are written in English.

## License

[MIT](LICENSE)
