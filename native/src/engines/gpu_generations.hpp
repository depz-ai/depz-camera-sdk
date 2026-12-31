// SPDX-License-Identifier: Apache-2.0
//
// The NVIDIA GPU generations of this host ("sm120": compute capability 12.0), from the
// driver (libcuda.so.1 / nvcuda.dll: cuInit, cuDeviceGetAttribute). The fetcher asks when it
// installs a component with per-generation files (TensorRT's builder resources); never
// asked by describing. Loading the driver library stays for the process. Internal.
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace depz::engines {

// Every GPU's "sm<major><minor>", sorted, no repeats; nullopt when the driver cannot
// be asked (no driver library, cuInit fails, no GPU).
std::optional<std::vector<std::string>> host_gpu_generations();

// GPU 0's compute capability as compat.json verified_on names an arch ("sm_86": 8.6), "" when
// the driver cannot be asked or has no GPU (the reference's model_base.gpu_arch).
std::string host_gpu_arch();

// The same for a computer whose /proc/device-tree/compatible text is `compatible`: a Jetson Orin
// ("nvidia,tegra234"; its GPU is part of the processor) is "sm_87" without asking the driver, whose
// start (cuInit) takes 1.3 to 2 s there; every other computer `ask_driver`.
std::string gpu_arch_of(const std::string &compatible, const std::function<std::string()> &ask_driver);

// The generations of `row_keys` to keep for a host: the host's when every one is listed,
// else all of them (an unknown generation, or none known, keeps everything).
std::vector<std::string> gpu_generations_to_keep(const std::vector<std::string> &row_keys,
                                                 const std::optional<std::vector<std::string>> &host);

}  // namespace depz::engines
