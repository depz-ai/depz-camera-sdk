// SPDX-License-Identifier: Apache-2.0
//
// DEPZ_EXCEPTION_VISIBLE: on an exception type that one of the SDK's images throws and
// another catches by type (libdepz, libdepz_depth, libdepz_inference, the engine plugins,
// the test programs). Everything is built with hidden visibility, which gives each image a
// typeinfo of its own; libstdc++ compares typeinfos by name, but libc++ on macOS by address,
// so a catch in another image missed the type there and the failure came out as `internal`
// (the macOS full ctest, 2026-12-04). With default visibility clang emits the typeinfo of
// such a class (no key function) as weak RTTI that is compared across images: on arm64
// macOS kept in each image and marked to be compared by name, on x86_64 macOS one weak
// symbol coalesced by the loader. Linux's libstdc++ compares by name and its version
// scripts keep the symbols local; MSVC compares by name: nothing to do. Android's libc++
// compares by address: its version scripts export these typeinfos (cmake/*_android.map) and
// libdepz is in the loader's global group (-z global), so every image binds to libdepz's. tests/cross_image
// throws and catches across two images.
#pragma once

#if defined(__GNUC__) || defined(__clang__)
#define DEPZ_EXCEPTION_VISIBLE __attribute__((visibility("default")))
#else
#define DEPZ_EXCEPTION_VISIBLE
#endif
