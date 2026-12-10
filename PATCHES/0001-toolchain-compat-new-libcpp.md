# PATCH 0001 — Toolchain compatibility: libc++ no_specializations (Xcode CLT 21 / macOS 27)
**Type**: build compatibility (zero behavioral change) · **Risk**: minimal · **Upstream alignment**: partial (upstream master fixed only std::less in commit f8752e1 "Fix Xcode 27 Build error"; the is_pod issue surfaces on even newer libc++ than upstream addressed)

## Problem
New libc++ (clang 21, macOS 27 SDK) marks `std::is_pod` and `std::less` with `[[clang::no_specializations__]]` — user specializations are hard compile errors even in C++17 mode. realm-core's vendored s2geometry specializes both:
1. `std::is_pod<T>` via DECLARE_POD macro (5 usage sites: s1angle.h, r1interval.h, s1interval.h, s2cellid.h, s2latlng.h)
2. `std::less<SearchState>` in s2polyline.cc

Additional instance found during build: cli_args.cpp used std::strtol without including <cstdlib> (newer libc++ no longer leaks it transitively).

## Fix
1. `base/macros.h`: DECLARE_POD macro reduced to the typedef only (specialization removed). Usage sites unchanged.
   - **Safety proof**: exhaustive grep confirms NOTHING in s2 or realm dispatches on `std::is_pod` — the annotation is dead weight. Additionally, modern compilers compute pod-ness intrinsically; the annotated types that are genuinely POD would be correctly classified without the specialization anyway.
2. `s2polyline.cc`: `std::less<SearchState>` specialization removed; `operator<` member added to SearchState with identical comparison logic (upstream's exact approach). Default `std::less` uses operator< — behavior identical.

## Validation
- Behavioral identity: comparison logic copied verbatim into member operator.
- Build verification: full storage library compiles on clang 21/macOS 27 (this is the test).
- s2-dependent functionality covered by existing core geo tests (run in later validation phases).

## Rollback
`git revert` this commit — restores upstream state (but build fails on new toolchains).
