// SPDX-License-Identifier: Apache-2.0
//
// macOS: the system's proxy (System Settings > Network > Proxies) for a URL. The system's
// libcurl reads the environment's variables only. As the reference (urllib's getproxies): one
// non-empty proxy variable, NO_PROXY included, and the system's settings are not asked.
//
// Internal. macOS only (the build leaves it out elsewhere).
#pragma once

#include <string>

namespace depz::net::macos {

struct SystemProxy {
  std::string proxy;    // as CURLOPT_PROXY takes it: "http://host:port", "socks5h://host:port"; "": none
  bool script = false;  // the settings name a proxy script (PAC, automatic discovery): not run
};

// The proxy the system's settings give for the URL, their exceptions applied (CFNetwork's own
// rule); none while the environment has a proxy variable.
SystemProxy system_proxy(const std::string &url);

// Tests: these settings (a CFDictionaryRef, kept by the caller) in place of the system's;
// nullptr: the system's again.
void set_settings_for_tests(const void *settings);

}  // namespace depz::net::macos
