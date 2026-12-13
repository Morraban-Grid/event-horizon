# ADR 0006: Third-party dependencies

Status: Accepted

## Decision
Dependencies are fetched with CMake `FetchContent` at pinned versions:
toml++ 3.4.0 (scenarios), CLI11 2.4.2 (command line), Catch2 3.7.1 (tests) and
Google Benchmark 1.9.1 (optional benchmarks).

## Consequences
- The first configure needs network access; there is no package manager step.
- `spdlog` from the original plan was not needed: the CLI prints plain text and
  the library reports problems with exceptions.
- toml++ and CLI11 are linked privately or only into the executable, so the
  public headers of `eh_core` expose no third-party types.
