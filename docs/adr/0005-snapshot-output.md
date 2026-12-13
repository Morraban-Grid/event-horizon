# ADR 0005: Snapshot formats and asynchronous writer

Status: Accepted

## Context
Disk I/O must not stall the physics loop, and long runs need a compact format
as well as a human-readable one.

## Decision
- Two formats: CSV in long format (17 significant digits, exact round trip) and
  a versioned little-endian binary format (SoA frames, 20-byte header).
- A dedicated `std::jthread` writes frames. A fixed pool of frame buffers
  circulates between the simulation and writer threads through two lock-free
  SPSC queues, so no memory is allocated per snapshot.
- When all buffers are in flight the producer waits (back-pressure); frames are
  never dropped and keep their order.
- Writer errors are stored and rethrown on the producer thread; the writer keeps
  draining so the producer cannot deadlock.

## Consequences
- The binary format is little-endian only (checked with a `static_assert`).
- Waiting uses yield-then-sleep backoff instead of C++20 `atomic::wait`, which
  is not available in every supported standard library.
