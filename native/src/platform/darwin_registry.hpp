// SPDX-License-Identifier: Apache-2.0
//
// macOS: every IOUSBHostDevice of the IORegistry with its ids, product string
// and serial number string, opening no device (Python: darwin._usb_devices,
// before its vendor filter: avf::depz_usb_devices). Empty when IOKit fails.
//
// Internal: never installed. macOS only.
#pragma once

#include <vector>

#include "platform/avf_rules.hpp"

namespace depz::platform {

std::vector<avf::RegistryDevice> registry_usb_devices();

}  // namespace depz::platform
