# Event Horizon

A headless-first simulator of orbits, planets, stars and black holes, written in
modern C++20 with concurrent and parallel computing at its core.

> Status: **v0.3 (1PN gravity and black holes)**. The project follows spec-driven development:
> every feature starts as a specification under [`specs/`](specs/).

## Features (v0.1)

- Newtonian N-body gravity with Plummer softening, in natural units (G = 1).
- Integrators: Leapfrog, Velocity Verlet and Yoshida4 (symplectic), and Hermite4 with an adaptive step (Aarseth criterion).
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
| v0.2 | Barnes-Hut, Yoshida4 and adaptive Hermite4 integrators, collisions and mergers | done ([spec 002](specs/002-scale-and-collisions/spec.md)) |
| v0.3 | Post-Newtonian (1PN) gravity, black holes with an absorbing horizon | done ([spec 003](specs/003-post-newtonian-black-holes/spec.md)) |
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
`--format csv|binary|both`, `--diagnostics-interval N`.

### Scenario files

```toml
name = "two-body"

[simulation]
integrator = "velocity_verlet"   # leapfrog, velocity_verlet, yoshida4 or hermite4
force = "direct"                 # or "barnes_hut" (default direct)
# theta = 0.5                    # Barnes-Hut opening angle, in (0, 2]
dt = 0.01
steps = 1000
output_interval = 10             # snapshot every 10 steps (default 1)
diagnostics_interval = 1         # diagnostics every N steps (default 1)
collisions = false               # merge bodies whose radii overlap
softening = 0.0                  # default 0
G = 1.0                          # default 1
threads = 0                      # default 0 (OpenMP default)

[[body]]
mass = 1000.0
position = [0.0, 0.0, 0.0]
velocity = [0.0, 0.0, 0.0]       # optional, default at rest
radius = 0.0                     # optional; 0 = point mass, never collides
```

**Adaptive time step** (Hermite4 with direct forces only): replace `steps` and
`output_interval` with

```toml
integrator = "hermite4"
time_step = "adaptive"
dt = 0.1                         # the largest step allowed
eta = 0.02                       # accuracy; smaller is more accurate (default 0.02)
end_time = 100.0
output_time_interval = 1.0       # default end_time (first and last frame only)
```

Unknown keys are rejected so typos are never silently ignored, and so are
combinations that cannot work, with a message naming the keys: `hermite4` with
`barnes_hut` (it needs jerks, which the tree code does not provide), `adaptive`
without `hermite4`, `steps` with `adaptive`, and so on. Shipped scenarios live in
[`scenarios/`](scenarios/):

| Scenario | What it shows | Time on the 4-thread development machine |
|----------|---------------|------------------------------------------|
| `two-body-circular` | A light body on a circular orbit | instant |
| `figure-eight` | Three equal masses on the figure-eight choreography | instant |
| `random-cluster` | 200 bodies, direct forces | a few seconds |
| `plummer-10k` | 10,000-body Plummer sphere, Barnes-Hut, energy drift 6.3e-6 | 7 s |
| `eccentric-kepler` | e = 0.9 orbit for 20 periods, adaptive Hermite4 (6,809 steps), drift 1.7e-5 | 0.02 s |
| `perihelion-precession` | 1PN: a planet at e = 0.5 advances its pericentre 0.2513 rad per orbit (c = 10, 10 orbits) | 0.05 s |
| `black-hole-accretion` | A black hole (r_s = 0.02) and 40 stars; 7 stars are absorbed and the horizon grows. Triggers the 1PN validity warning on purpose | 5 s |
| `cold-collapse` | 1,000 bodies at rest collapse and merge (993 mergers, 7 bodies left), `E + lost_energy` drift 1.3e-6 | 3.5 s |

Regenerate or vary the cluster scenarios with `generate-cluster` (`--model`
`uniform|cold|plummer`, `--radius`, `--force`, `--collisions`, ...); the exact
command is in the header of each file.

Choosing an integrator: Velocity Verlet and Yoshida4 are symplectic, so their energy
error stays bounded over very long runs; Yoshida4 is fourth order (about a million
times smaller drift than Velocity Verlet on a circular orbit at the same step, for
three force evaluations per step). Hermite4 with the adaptive step handles
eccentric orbits and close encounters best, but its energy error grows steadily
with time, so use it for tens of orbits rather than thousands.

With `collisions = true` bodies whose radii overlap are merged after every step
(mass, momentum and centre of mass conserved; the heavier body keeps its id). The
energy that the merges change is reported in `lost_energy`, and the reported
energy drift is computed on `E + lost_energy`. Adaptive runs also shorten the step
before a close encounter so fast bodies cannot skip through each other; fixed-step
runs cannot, so pick `dt` small enough.

**Post-Newtonian gravity (1PN).** Add `speed_of_light = c` and `integrator = "pn_verlet"`
(direct force, fixed step) to use the Einstein-Infeld-Hoffmann equations of motion, which
add the relativistic corrections of order `1/c²`: orbits precess (a planet's pericentre
advances `6πGM/(c²a(1−e²))` per orbit, which the test suite checks to 1%). In units with
`G = 1`, `c` sets how relativistic the system is; the number that matters is
`GM/(c²r)`, and the model is only trustworthy while it stays small (spec 003 warns below `r = 10 r_s`, that is about 0.05).
`diagnostics.csv` then has extra columns `pn_energy,pn_px,pn_py,pn_pz`, the conserved 1PN
energy and momentum, and the reported energy drift is computed on `pn_energy`, plus
`d_over_rs` and `v_over_c`, the validity indicators below. `speed_of_light` has no default:
it is always explicit, because the units are the user's (ADR 0012).

**Black holes.** Mark a body `black_hole = true` (needs `speed_of_light` and a positive
mass; `radius` must not be given). Its horizon radius is `r_s = 2GM/c²`. With
`collisions = true`, a body that comes within `r_s + radius` is absorbed: the black hole
keeps its id, gains the mass, momentum and centre of mass, and its horizon grows linearly
with the new mass. Two black holes merge the same way. Bodies of radius 0 are never
absorbed. Expect a large energy drift in runs where bodies fall in: 1PN does not conserve
energy that close to a horizon (ADR 0012). This is a Newtonian-style accretion model on top of 1PN, **not** exact general
relativity: no light bending, no frame dragging, no gravitational waves. At the end of
a run the CLI warns if any body came closer than `10 r_s` to a black hole or moved faster
than `0.3 c`, where 1PN is no longer trustworthy. See ADR 0012.

See [spec 003](specs/003-post-newtonian-black-holes/spec.md) and ADRs 0010 to 0012.

The diagnostics use the exact O(N²) potential, so on large systems set
`diagnostics_interval` (or `--diagnostics-interval N`); the program warns above
20,000 bodies.

### Output files

| File | Content |
|------|---------|
| `diagnostics.csv` | A row every `diagnostics_interval` steps (and at every snapshot): kinetic, potential and total energy, relative energy drift of `E + lost_energy`, linear and angular momentum, `lost_energy`, body count |
| `snapshots.csv` | Long format, one row per body per snapshot: `step,time,id,mass,x,y,z,vx,vy,vz,kind` (`id` is the stable body id; `kind` is 0 for an ordinary body, 1 for a black hole) |
| `snapshots.ehs` | Same frames in a compact little-endian binary format, version 3: each frame has its own body count, the ids, the kinds and the radii, because merges change N (layout in [`src/io/binary_snapshot.hpp`](src/io/binary_snapshot.hpp)); version 1 and 2 files from v0.1 and v0.2 are still read |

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
