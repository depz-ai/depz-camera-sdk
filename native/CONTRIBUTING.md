<!-- SPDX-License-Identifier: Apache-2.0 -->
# Contributing to the native SDK

## The reference comes first

The behaviour of the SDK is defined by its reference implementation (Python)
and by the contracts (data and test vectors) made from it. The native SDK
follows them: a change of behaviour - an algorithm, a default, an error, a
format - is made in the reference and its contracts first, and then here,
where the parity harness checks it against the vectors. A pull request that
changes behaviour only here cannot be taken as it is: describe the change in
an issue, and it is carried into the reference first. Fixes of the port
itself (a crash, a leak, a platform, the build) are welcome directly.

## Build and test

```bash
cmake -S . -B build -G "Unix Makefiles" -DDEPZ_WARNINGS_AS_ERRORS=ON
cmake --build build -j 10
ctest --test-dir build -j 10 --output-on-failure
```

Every change keeps `ctest` green with warnings as errors. A new C function
gets a test in `tests/abi_tests.cpp`; a new header function is found by the
export check on its own.

## Style

- C++20 inside, C99 for the headers and C examples, C++17 for `depz.hpp`.
- `clang-format` with `.clang-format` (Google based, 120 columns);
  `.clang-tidy` lists the checks; `.editorconfig` the whitespace.
- Every source file starts with `SPDX-License-Identifier: Apache-2.0`.
- The C ABI: every struct starts with `struct_size`, fields are only
  appended, enums and status codes only appended, `*_init` functions are
  `static inline`; no C++ exception crosses the interface (`guarded` in
  `src/common/abi.hpp`); a failing call sets the thread's last error.
- `include/depz/*` are copies of the contract headers, written by the
  development repository's `scripts/export_contracts.py`: change the
  contract, not the copy.
  So are `src/timing/*.inc` and `src/cameras/camera_models.inc`, and
  `tests/open_fixtures.inc` (the unit tests' cases, made by the reference
  through `tools/native/make_open_fixtures.py`): never edited by hand.

## Adding an extension

The four extension points (an own frame source, pipeline stage, inference
engine, depth model) are vtables in C and base classes in `depz.hpp`; each
has an example in `examples/` that ctest runs. To add an example, put the
file in `examples/`, add one `depz_example(<name> <file>)` line to
`examples/CMakeLists.txt` and keep it short: it is documentation that runs.

A new kind of extension point is a change of the interface: it is drawn in
the contract (`c_api.md`, section 12) with the reference's interface beside
it, then implemented here with a vtable (`struct_size`, `user`, `release`),
a base class in `depz.hpp`, a test and an example.

## Closed parts

Some parts of the SDK are closed and are linked in from a separate tree
when it is present (`DEPZ_WITH_PRIVATE`). This open tree always builds and
tests on its own: a closed entry point returns `DEPZ_E_UNAVAILABLE`, and
`tests/abi_tests.cpp` checks that it does.

## Licence

The native SDK is licensed under the Apache License, Version 2.0 (`LICENSE`,
`NOTICE`). Contributions are accepted under the same licence, as its
section 5 states: a contribution you submit is under Apache-2.0 unless you
say otherwise. There is no contributor licence agreement (CLA) for now.
