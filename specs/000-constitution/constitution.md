# Constitution

Non-negotiable principles for Event Horizon. Every spec, plan and change must
comply with them.

1. **Spec first.** No feature is implemented without an approved spec in
   `specs/`. Code and tests are derived from the spec.
2. **English only.** Code, comments, documentation, commit messages and issues.
3. **Headless core.** The simulation core has no dependency on rendering or UI.
4. **Correctness before speed.** Physical accuracy is validated against analytic
   solutions before any optimization is merged.
5. **Measurable acceptance.** Each requirement has a testable criterion
   (e.g. energy drift bounds, speedup targets).
6. **Thread-safety by design.** Shared mutable state is avoided; concurrency is
   verified with ThreadSanitizer in CI.
7. **Portable.** Linux, Windows and macOS with GCC, Clang and MSVC.
8. **Modern C++20.** RAII, no raw owning pointers, concepts over virtual
   dispatch in hot paths.
9. **Double precision** for all physical quantities unless a spec states otherwise.
10. **Decisions are recorded** as ADRs in `docs/adr/`.
