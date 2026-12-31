// SPDX-License-Identifier: Apache-2.0
//
// Setting an environment variable while other threads of the process read the environment (an engine
// plugin whose runtime takes a setting by a variable only).
//
// glibc before 2.41 keeps the table of the variables in memory it reallocates for every NEW variable:
// setenv frees the table a getenv of another thread is walking, and that thread reads what the memory
// holds next (a segmentation fault in getenv, seen in the viewer's scanner on 2026-12-31). Here a new
// variable is put into a new table, which then takes the old one's place; no table is freed, so a
// reader ends its walk on the one it began with. A variable that is there already is replaced in its
// place by setenv, which frees nothing. Other systems lock their environment.
#pragma once

#include <cstdlib>

#if defined(__GLIBC__)
#include <unistd.h>

#include <mutex>
#include <string>
#include <vector>
#endif

namespace depz::environment {

// POSIX only (Windows: _putenv_s). A few hundred bytes stay for the process's lifetime per new variable.
#if !defined(_WIN32)
inline void set(const char *name, const char *value) {
#if defined(__GLIBC__)
  static std::mutex mutex;
  const std::lock_guard<std::mutex> lock(mutex);
  if (std::getenv(name) == nullptr) {
    char **old = __atomic_load_n(&environ, __ATOMIC_ACQUIRE);
    size_t n = 0;
    while (old != nullptr && old[n] != nullptr) ++n;
    // Never freed, neither the table nor its new entry: a reader may hold either.
    static auto &tables = *new std::vector<std::vector<char *> *>;
    static auto &entries = *new std::vector<std::string *>;
    entries.push_back(new std::string(std::string(name) + "=" + value));
    tables.push_back(new std::vector<char *>(n + 2));
    char **table = tables.back()->data();
    for (size_t i = 0; i < n; ++i) table[i] = old[i];
    table[n] = entries.back()->data();
    table[n + 1] = nullptr;
    __atomic_store_n(&environ, table, __ATOMIC_RELEASE);
    return;
  }
#endif
  ::setenv(name, value, 1);
}
#endif

}  // namespace depz::environment
