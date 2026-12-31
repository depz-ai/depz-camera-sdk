// SPDX-License-Identifier: Apache-2.0
#include "engines/gpu_generations.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace depz::engines {

namespace {

// The driver API's types of the four calls (cuda.h; not included: no toolkit needed).
using CUresult = int;
using CUdevice = int;
constexpr int kComputeCapabilityMajor = 75, kComputeCapabilityMinor = 76;  // CUdevice_attribute

void *driver_symbol(const char *name) {
#if defined(_WIN32)
  static HMODULE lib = LoadLibraryExA("nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  return lib ? reinterpret_cast<void *>(GetProcAddress(lib, name)) : nullptr;
#else
  static void *lib = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
  return lib ? dlsym(lib, name) : nullptr;
#endif
}

}  // namespace

std::optional<std::vector<std::string>> host_gpu_generations() {
  const auto init = reinterpret_cast<CUresult (*)(unsigned)>(driver_symbol("cuInit"));
  const auto count = reinterpret_cast<CUresult (*)(int *)>(driver_symbol("cuDeviceGetCount"));
  const auto get = reinterpret_cast<CUresult (*)(CUdevice *, int)>(driver_symbol("cuDeviceGet"));
  const auto attr = reinterpret_cast<CUresult (*)(int *, int, CUdevice)>(driver_symbol("cuDeviceGetAttribute"));
  if (!init || !count || !get || !attr || init(0) != 0) return std::nullopt;
  int n = 0;
  if (count(&n) != 0 || n <= 0) return std::nullopt;
  std::set<std::string> out;
  for (int i = 0; i < n; i++) {
    CUdevice d = 0;
    int major = 0, minor = 0;
    if (get(&d, i) != 0 || attr(&major, kComputeCapabilityMajor, d) != 0 || attr(&minor, kComputeCapabilityMinor, d) != 0)
      return std::nullopt;
    out.insert("sm" + std::to_string(major) + std::to_string(minor));
  }
  return std::vector<std::string>(out.begin(), out.end());
}

std::string gpu_arch_of(const std::string &compatible, const std::function<std::string()> &ask_driver) {
  // NUL-separated names ("nvidia,p3737-0000+p3701-0000", "nvidia,p3701-0000", "nvidia,tegra234")
  const std::string names = '\0' + compatible + '\0', orin = std::string("\0nvidia,tegra234\0", 17);
  return names.find(orin) != std::string::npos ? "sm_87" : ask_driver();
}

std::string host_gpu_arch() {
  const auto init = reinterpret_cast<CUresult (*)(unsigned)>(driver_symbol("cuInit"));
  const auto get = reinterpret_cast<CUresult (*)(CUdevice *, int)>(driver_symbol("cuDeviceGet"));
  const auto attr = reinterpret_cast<CUresult (*)(int *, int, CUdevice)>(driver_symbol("cuDeviceGetAttribute"));
  if (!init || !get || !attr) return "";
  std::string compatible;
#if defined(__linux__)
  std::ifstream in("/proc/device-tree/compatible", std::ios::binary);
  compatible.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
#endif
  return gpu_arch_of(compatible, [&]() -> std::string {
    CUdevice d = 0;
    int major = 0, minor = 0;
    if (init(0) != 0 || get(&d, 0) != 0 || attr(&major, kComputeCapabilityMajor, d) != 0 ||
        attr(&minor, kComputeCapabilityMinor, d) != 0 || major <= 0)
      return "";
    return "sm_" + std::to_string(major) + std::to_string(minor);
  });
}

std::vector<std::string> gpu_generations_to_keep(const std::vector<std::string> &row_keys,
                                                 const std::optional<std::vector<std::string>> &host) {
  if (!host || host->empty()) return row_keys;
  for (const auto &g : *host)
    if (std::find(row_keys.begin(), row_keys.end(), g) == row_keys.end()) return row_keys;
  return *host;
}

}  // namespace depz::engines
