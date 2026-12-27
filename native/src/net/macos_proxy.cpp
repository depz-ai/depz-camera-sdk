// SPDX-License-Identifier: Apache-2.0
//
// macOS: the system's proxy for a URL: see macos_proxy.hpp.
#include "net/macos_proxy.hpp"

#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>

#include <atomic>
#include <cstdlib>

namespace depz::net::macos {

namespace {

std::atomic<const void *> g_test_settings{nullptr};

struct Ref {  // a CF object of ours, released
  CFTypeRef ref;
  explicit Ref(CFTypeRef r) : ref(r) {}
  ~Ref() {
    if (ref != nullptr) CFRelease(ref);
  }
  Ref(const Ref &) = delete;
  Ref &operator=(const Ref &) = delete;
};

bool environment_names_a_proxy() {
  for (const char *name : {"https_proxy", "HTTPS_PROXY", "http_proxy", "HTTP_PROXY", "all_proxy", "ALL_PROXY",
                           "no_proxy", "NO_PROXY"})
    if (const char *v = std::getenv(name); v != nullptr && *v != '\0') return true;
  return false;
}

std::string text(CFTypeRef s) {
  if (s == nullptr || CFGetTypeID(s) != CFStringGetTypeID()) return "";
  char buf[1024];
  return CFStringGetCString(static_cast<CFStringRef>(s), buf, sizeof buf, kCFStringEncodingUTF8) ? buf : "";
}

}  // namespace

SystemProxy system_proxy(const std::string &url) {
  if (environment_names_a_proxy()) return {};
  const void *test = g_test_settings.load();
  const Ref settings(test != nullptr ? CFRetain(test) : CFNetworkCopySystemProxySettings());
  const Ref target(CFURLCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(url.data()),
                                        static_cast<CFIndex>(url.size()), kCFStringEncodingUTF8, nullptr));
  if (settings.ref == nullptr || target.ref == nullptr) return {};
  const Ref list(CFNetworkCopyProxiesForURL(static_cast<CFURLRef>(target.ref),
                                            static_cast<CFDictionaryRef>(settings.ref)));
  if (list.ref == nullptr) return {};
  SystemProxy out;
  const auto proxies = static_cast<CFArrayRef>(list.ref);
  for (CFIndex i = 0; i < CFArrayGetCount(proxies); i++) {  // in the system's order: the first that can be used
    const auto p = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(proxies, i));
    const CFTypeRef type = CFDictionaryGetValue(p, kCFProxyTypeKey);
    if (type == nullptr) continue;
    if (CFEqual(type, kCFProxyTypeNone)) return out;
    if (CFEqual(type, kCFProxyTypeAutoConfigurationURL) || CFEqual(type, kCFProxyTypeAutoConfigurationJavaScript)) {
      out.script = true;
      continue;
    }
    const bool socks = CFEqual(type, kCFProxyTypeSOCKS);
    if (!socks && !CFEqual(type, kCFProxyTypeHTTP) && !CFEqual(type, kCFProxyTypeHTTPS)) continue;
    std::string host = text(CFDictionaryGetValue(p, kCFProxyHostNameKey));
    if (host.empty()) continue;
    if (host.find(':') != std::string::npos && host.front() != '[') host = "[" + host + "]";  // IPv6
    int port = 0;
    const CFTypeRef number = CFDictionaryGetValue(p, kCFProxyPortNumberKey);
    if (number != nullptr && CFGetTypeID(number) == CFNumberGetTypeID())
      CFNumberGetValue(static_cast<CFNumberRef>(number), kCFNumberIntType, &port);
    // an "HTTPS" proxy is the one for https:// URLs; it is itself spoken to over http
    out.proxy = (socks ? "socks5h://" : "http://") + host + (port > 0 ? ":" + std::to_string(port) : "");
    return out;
  }
  return out;
}

void set_settings_for_tests(const void *settings) {
  g_test_settings.store(settings);
}

}  // namespace depz::net::macos
