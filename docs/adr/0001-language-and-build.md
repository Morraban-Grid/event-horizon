# ADR 0001: C++20 and CMake

Status: Accepted

## Context
The project needs high performance, fine control over memory layout and
first-class concurrency primitives.

## Decision
Use C++20 built with CMake (>= 3.24) and CMake presets.

## Consequences
Concepts, `std::jthread`, `std::span` and ranges are available. Compilers must
be recent (GCC 11+, Clang 14+, MSVC 19.30+).
