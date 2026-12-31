// SPDX-License-Identifier: Apache-2.0
//
// common/environment.hpp: a variable set while other threads read the environment.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#include "common/environment.hpp"

TEST_CASE("a new variable is seen, an existing one replaced, one unset set again") {
  depz::environment::set("DEPZ_UNIT_ENV_A", "1");
  CHECK(std::string(std::getenv("DEPZ_UNIT_ENV_A")) == "1");
  depz::environment::set("DEPZ_UNIT_ENV_A", "two");
  CHECK(std::string(std::getenv("DEPZ_UNIT_ENV_A")) == "two");
  ::unsetenv("DEPZ_UNIT_ENV_A");
  CHECK(std::getenv("DEPZ_UNIT_ENV_A") == nullptr);
  depz::environment::set("DEPZ_UNIT_ENV_A", "3");
  CHECK(std::string(std::getenv("DEPZ_UNIT_ENV_A")) == "3");
  ::setenv("DEPZ_UNIT_ENV_B", "4", 1);  // the C library goes on from the new table
  CHECK(std::string(std::getenv("DEPZ_UNIT_ENV_A")) == "3");
  CHECK(std::string(std::getenv("DEPZ_UNIT_ENV_B")) == "4");
}

// With ::setenv in place of environment::set this ends in a segmentation fault in getenv on glibc
// before 2.41 (the crash of the viewer's scanner, 2026-12-31).
TEST_CASE("threads read the environment while new variables are set") {
  std::atomic<bool> stop{false};
  std::atomic<long> found{0};
  std::vector<std::thread> readers;
  for (int t = 0; t < 4; ++t)
    readers.emplace_back([&] {
      while (!stop) {
        if (std::getenv("DEPZ_UNIT_NOT_THERE") != nullptr) ++found;
        delete[] new char[1024];  // what else a program does with the memory a table leaves
      }
    });
  std::vector<char *> held;
  for (int i = 0; i < 3000; ++i) {
    depz::environment::set(("DEPZ_UNIT_NEW_" + std::to_string(i)).c_str(), "1");
    held.push_back(static_cast<char *>(std::malloc(static_cast<size_t>(i) * 8 + 640)));
    for (size_t k = 0; k < 640; ++k) held.back()[k] = 0x60;
  }
  stop = true;
  for (auto &t : readers) t.join();
  for (char *p : held) std::free(p);
  CHECK(found == 0);
  CHECK(std::getenv("DEPZ_UNIT_NEW_2999") != nullptr);
}
