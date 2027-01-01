// SPDX-License-Identifier: Apache-2.0
#include "net/http.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include "common/file64.hpp"
#include "engines/errors.hpp"
#include "common/pin_library.hpp"
#include "common/progress.hpp"
#include "common/u8path.hpp"
#include "common/thread_name.hpp"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && TARGET_OS_IPHONE
#include "net/ios_http.hpp"
#define DEPZ_NET_IOS 1
#elif defined(__APPLE__)
#include "net/macos_proxy.hpp"
#endif
#ifndef DEPZ_NET_IOS
#define DEPZ_NET_IOS 0
#endif

#if !defined(_WIN32)
#include <arpa/inet.h>
#include <dlfcn.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#else
// after windows.h (common/u8path.hpp)
#include <winhttp.h>
#endif

#ifndef DEPZ_BUNDLED_CURL
#define DEPZ_BUNDLED_CURL 0
#endif

#if DEPZ_BUNDLED_CURL
// Android: libcurl + mbedTLS linked in, hidden (cmake/AndroidCurl.cmake; docs/architecture/
// android-http.md). Declared here as the dlsym'd ones are typed below: no curl header.
extern "C" {
int curl_global_init(long);
void *curl_easy_init(void);
int curl_easy_setopt(void *, int, ...);
int curl_easy_perform(void *);
int curl_easy_getinfo(void *, int, ...);
void curl_easy_cleanup(void *);
const char *curl_easy_strerror(int);
void *curl_version_info(int);
void *curl_slist_append(void *, const char *);
void curl_slist_free_all(void *);
}
#endif

using depz::engines::EngineError;

namespace depz::net {

static std::string url_host(const std::string &url);  // below

Limits &limits() {
  static Limits l;
  return l;
}

namespace {

// ---- file:// ---------------------------------------------------------------------

// "file:///a/b%20c" -> "/a/b c" (percent-decoding; a host part other than
// "localhost" is refused); on Windows "file:///C:/a" -> "C:/a".
std::string file_url_path(const std::string &url) {
  std::string rest = url.substr(7);
  if (rest.rfind("localhost/", 0) == 0) rest = rest.substr(9);
  if (rest.empty() || rest[0] != '/')
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a file:// URL names a host", {{"url", url}});
  std::string out;
  for (size_t i = 0; i < rest.size(); i++) {
    // (a % that no two hex digits follow is itself: a folder named "100%set")
    if (rest[i] == '%' && i + 2 < rest.size() && std::isxdigit(static_cast<unsigned char>(rest[i + 1])) &&
        std::isxdigit(static_cast<unsigned char>(rest[i + 2]))) {
      out += static_cast<char>(std::stoi(rest.substr(i + 1, 2), nullptr, 16));
      i += 2;
    } else {
      out += rest[i];
    }
  }
#if defined(_WIN32)
  // file:///C:/a -> C:/a (the drive's path, not the root's)
  if (out.size() >= 3 && out[0] == '/' && std::isalpha(static_cast<unsigned char>(out[1])) && out[2] == ':')
    out.erase(0, 1);
#endif
  return out;
}

void fetch_file(const FetchRequest &req) {
  const std::string path = file_url_path(req.url);
  FILE *f = u8::fopen(path, "rb");
  if (f == nullptr) throw EngineError(DEPZ_E_NOT_FOUND, "the file is not there", {{"url", req.url}});
  depz::file64::seek(f, 0, SEEK_END);
  const int64_t end = depz::file64::tell(f);
  const uint64_t total = end < 0 ? 0 : static_cast<uint64_t>(end);
  if (req.offset > total) {
    std::fclose(f);
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the resume offset is past the end of the file",
                      {{"url", req.url}, {"offset", req.offset}, {"size", total}});
  }
  depz::file64::seek(f, static_cast<int64_t>(req.offset), SEEK_SET);
  static thread_local char buf[1 << 16];
  uint64_t done = req.offset;
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
    if (!req.sink(buf, n)) {
      std::fclose(f);
      throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
    }
    done += n;
    if (req.progress && !req.progress(done, total)) {
      std::fclose(f);
      throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
    }
  }
  const bool bad = std::ferror(f) != 0;
  std::fclose(f);
  if (bad) throw EngineError(DEPZ_E_IO_ERROR, "the file cannot be read", {{"url", req.url}});
}

// ---- libcurl, loaded at run time ---------------------------------------------------
// Only the easy interface and curl_version_info. The values below are libcurl's ABI
// (curl/curl.h; stable since 7.x): declared here, so that no curl header is needed.

using CURL = void;
using CURLcode = int;
#if !DEPZ_NET_IOS
constexpr int kOptUrl = 10002, kOptWriteFunction = 20011, kOptWriteData = 10001, kOptFollowLocation = 52, kOptMaxRedirs = 68,
              kOptFailOnError = 45, kOptResumeFromLarge = 30116, kOptXferInfoFunction = 20219,
              kOptXferInfoData = 10057, kOptNoProgress = 43, kOptUserAgent = 10018, kOptProtocols = 181,
              kOptRedirProtocols = 182, kOptErrorBuffer = 10010,
              kOptLowSpeedLimit = 19, kOptLowSpeedTime = 20, kOptNoSignal = 99, kOptQuickExit = 322, kOptCustomRequest = 10036,
              kOptPostFields = 10015, kOptPostFieldSizeLarge = 30120, kOptHttpHeader = 10023,
              kOptTimeoutMs = 155, kOptConnectTimeoutMs = 156, kOptCaPath = 10097, kOptCaInfo = 10065,
              kOptResolve = 10203;
constexpr CURLcode kCurlOperationTimedOut = 28;  // CURLE_OPERATION_TIMEDOUT
// no connection made: CURLE_COULDNT_RESOLVE_PROXY, _COULDNT_RESOLVE_HOST, _COULDNT_CONNECT
constexpr CURLcode kCurlCouldntResolveProxy = 5, kCurlCouldntResolveHost = 6, kCurlCouldntConnect = 7;
constexpr int kInfoResponseCode = 0x200000 + 2;
constexpr int kInfoNameLookupTime = 0x300000 + 4, kInfoConnectTime = 0x300000 + 5;  // seconds, 0: not reached
constexpr long kProtoHttp = 1, kProtoHttps = 2;
constexpr long kGlobalDefault = 3;
constexpr int kCurlErrorSize = 256;
constexpr int kCurlAbortedByCallback = 42;
constexpr int kCurlRangeError = 33;  // CURLE_RANGE_ERROR: the server ignored a resume's Range
#endif

struct CurlVersionInfo {  // the first fields of curl_version_info_data (every age)
  int age;
  const char *version;
  unsigned int version_num;
};

struct Curl {
  void *lib = nullptr;
  std::string why_not, version;
  std::string ca_path;  // the bundled libcurl (Android): the platform's CA directory
  CURLcode (*global_init)(long) = nullptr;
  CURL *(*easy_init)() = nullptr;
  CURLcode (*easy_setopt)(CURL *, int, ...) = nullptr;
  CURLcode (*easy_perform)(CURL *) = nullptr;
  CURLcode (*easy_getinfo)(CURL *, int, ...) = nullptr;
  void (*easy_cleanup)(CURL *) = nullptr;
  const char *(*easy_strerror)(CURLcode) = nullptr;
  CurlVersionInfo *(*version_info)(int) = nullptr;
  void *(*slist_append)(void *, const char *) = nullptr;  // struct curl_slist *
  void (*slist_free_all)(void *) = nullptr;
};

std::mutex g_curl_mutex;
std::string g_soname_override;
Curl *g_curl = nullptr;

#if DEPZ_BUNDLED_CURL
// The platform's certificate store, as a directory of one certificate per file: the updatable
// Conscrypt APEX's (Android 14+) when it is there, else the system image's. User-added
// certificates (/data/misc/user/0/cacerts-added) are never read: apps do not trust them by default.
std::string android_ca_path() {
  for (const char *dir : {"/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts"}) {
    struct stat st {};
    if (::stat(dir, &st) == 0 && S_ISDIR(st.st_mode)) return dir;
  }
  return "";
}
#endif

#if !defined(_WIN32) && !DEPZ_NET_IOS  // Windows: WinHTTP, iOS: URLSession, not libcurl
#if !DEPZ_BUNDLED_CURL
const char *default_soname() {
#if defined(__APPLE__)
  return "/usr/lib/libcurl.4.dylib";
#else
  return "libcurl.so.4";
#endif
}
#endif

const char *kNoCurl =
    "https downloads need the system's libcurl, which is not installed: install it (Debian, Ubuntu, "
    "Raspberry Pi OS: the package libcurl4, libcurl4t64 on Debian 13), or install offline with "
    "`depz engines install --from <archive>`";
#endif

// The process's libcurl, loaded once (by soname: the system's, never one of ours).
Curl &curl() {
  std::lock_guard<std::mutex> lock(g_curl_mutex);
  if (g_curl) return *g_curl;
  auto *c = new Curl();
#if defined(_WIN32)
  c->why_not = "Windows: https downloads use WinHTTP, not libcurl";
#elif DEPZ_NET_IOS
  c->why_not = "iOS: https downloads use the system's URLSession, not libcurl";
#elif DEPZ_BUNDLED_CURL
  if (!g_soname_override.empty()) {  // the tests' "no libcurl here", as on the other systems
    c->why_not = kNoCurl;
  } else {
    c->global_init = &curl_global_init;
    c->easy_init = &curl_easy_init;
    c->easy_setopt = &curl_easy_setopt;
    c->easy_perform = &curl_easy_perform;
    c->easy_getinfo = &curl_easy_getinfo;
    c->easy_cleanup = &curl_easy_cleanup;
    c->easy_strerror = &curl_easy_strerror;
    c->version_info = reinterpret_cast<CurlVersionInfo *(*)(int)>(&curl_version_info);
    c->slist_append = &curl_slist_append;
    c->slist_free_all = &curl_slist_free_all;
    CurlVersionInfo *v = c->version_info(0);
    c->version = std::string(v && v->version ? v->version : "") + ", bundled (Android)";
    c->ca_path = android_ca_path();
    if (c->ca_path.empty())
      c->why_not = "https needs the system's certificate store, which this device does not have "
                   "(/apex/com.android.conscrypt/cacerts, /system/etc/security/cacerts)";
    else if (c->global_init(kGlobalDefault) != 0)
      c->why_not = "the bundled libcurl did not initialise";
  }
#else
  const std::string soname = g_soname_override.empty() ? default_soname() : g_soname_override;
  // NODELETE: a lookup that was not waited for (kOptQuickExit) runs on in its code
  c->lib = dlopen(soname.c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
  if (c->lib == nullptr) {
    c->why_not = kNoCurl;
  } else {
    auto sym = [&](auto &fn, const char *name) {
      fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(c->lib, name));
      return fn != nullptr;
    };
    if (!(sym(c->global_init, "curl_global_init") && sym(c->easy_init, "curl_easy_init") &&
          sym(c->easy_setopt, "curl_easy_setopt") && sym(c->easy_perform, "curl_easy_perform") &&
          sym(c->easy_getinfo, "curl_easy_getinfo") && sym(c->easy_cleanup, "curl_easy_cleanup") &&
          sym(c->easy_strerror, "curl_easy_strerror") && sym(c->version_info, "curl_version_info") &&
          sym(c->slist_append, "curl_slist_append") && sym(c->slist_free_all, "curl_slist_free_all"))) {
      c->why_not = "the system's libcurl lacks a function the SDK uses";
    } else {
      CurlVersionInfo *v = c->version_info(0);
      c->version = v && v->version ? v->version : "";
      if (!v || v->version_num < kLibcurlMinVersionNum) {
        c->why_not = "the system's libcurl " + c->version + " is older than 7.32.0, the oldest the SDK uses";
      } else if (c->global_init(kGlobalDefault) != 0) {
        c->why_not = "the system's libcurl did not initialise";
      }
    }
  }
#endif
  g_curl = c;
  return *c;
}

#if !defined(_WIN32) && !DEPZ_NET_IOS  // Windows: fetch_winhttp below; iOS: ios_http.mm
// The bundled libcurl (Android) is given the platform's store, and only it (no CA file of the
// build host's); the system's libcurl keeps its own. Verification is never turned off.
void set_ca(Curl &c, CURL *h) {
  if (c.ca_path.empty()) return;
  c.easy_setopt(h, kOptCaInfo, static_cast<const char *>(nullptr));
  c.easy_setopt(h, kOptCaPath, c.ca_path.c_str());
}

// macOS: the system's proxy for the URL, which libcurl does not read (the environment's it reads
// itself). It then serves the whole transfer, a redirect's target included.
void set_system_proxy(Curl &c, CURL *h, const std::string &url) {
#if defined(__APPLE__)
  constexpr int kOptProxy = 10004;
  if (const std::string proxy = macos::system_proxy(url).proxy; !proxy.empty())
    c.easy_setopt(h, kOptProxy, proxy.c_str());
#else
  (void)c, (void)h, (void)url;
#endif
}

struct Transfer {
  const FetchRequest *req;
  uint64_t received = 0;
  bool stopped = false;
};

size_t on_data(char *p, size_t size, size_t n, void *user) {
  auto *t = static_cast<Transfer *>(user);
  const size_t bytes = size * n;
  if (!t->req->sink(p, bytes)) {
    t->stopped = true;
    return 0;
  }
  t->received += bytes;
  return bytes;
}

int on_progress(void *user, int64_t dltotal, int64_t dlnow, int64_t, int64_t) {
  auto *t = static_cast<Transfer *>(user);
  if (!t->req->progress) return 0;
  const uint64_t total = dltotal > 0 ? t->req->offset + static_cast<uint64_t>(dltotal) : 0;
  if (!t->req->progress(t->req->offset + static_cast<uint64_t>(dlnow), total)) {
    t->stopped = true;
    return 1;
  }
  return 0;
}

// What `work` returns, or T() when it has not ended after `seconds` or go_on() said false: it then runs
// on in its thread, and nobody waits for it.
template <typename T>
T within(double seconds, std::function<T()> work, const std::function<bool()> &go_on) {
  struct Shared {
    std::mutex mu;
    std::condition_variable done;
    std::optional<T> out;
  };
  const auto shared = std::make_shared<Shared>();
  std::thread worker([shared, work = std::move(work)] {
    const threads::Named thread_name(threads::kHttp);
    T out = work();
    const std::lock_guard<std::mutex> lock(shared->mu);
    shared->out = std::move(out);
    shared->done.notify_all();
  });
  const auto until = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
  std::unique_lock<std::mutex> lock(shared->mu);
  while (!shared->out && std::chrono::steady_clock::now() < until) {
    shared->done.wait_for(lock, std::chrono::milliseconds(200));
    if (shared->out) break;
    lock.unlock();
    const bool on = go_on();
    lock.lock();
    if (!on) break;
  }
  const bool ended = shared->out.has_value();
  T out = ended ? std::move(*shared->out) : T();
  lock.unlock();
  if (ended) {
    worker.join();
  } else {
    detail::pin_library();
    worker.detach();
  }
  return out;
}

// The host's first IPv4 address by the system's lookup, "": none. It blocks for as long as the system
// asks: 10 s and more a name server on Linux, 30 s and more on macOS, when none answers.
std::string ipv4_of(const std::string &host) {
  addrinfo hints{}, *found = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), nullptr, &hints, &found) != 0 || found == nullptr) return "";
  char text[INET_ADDRSTRLEN] = {};
  const bool ok = inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(found->ai_addr)->sin_addr, text, sizeof text) != nullptr;
  freeaddrinfo(found);
  return ok ? text : "";
}

// "host:port:address" for CURLOPT_RESOLVE (ipv4_of); "": none within Limits::lookup_s, or the host is an
// address already. go_on: asked several times a second meanwhile, false ends the wait.
std::string ipv4_entry(const std::string &url, const std::function<bool()> &go_on) {
  const std::string host = url_host(url);
  in6_addr any{};
  if (host.empty() || inet_pton(AF_INET, host.c_str(), &any) == 1 || inet_pton(AF_INET6, host.c_str(), &any) == 1) return "";
  std::string port = url.rfind("https://", 0) == 0 ? "443" : "80";
  const size_t from = url.find("://") + 3;
  const std::string authority = url.substr(from, url.find_first_of("/?#", from) - from);
  const size_t colon = authority.rfind(':');
  if (colon != std::string::npos && colon + 1 < authority.size() && authority.find('@', colon) == std::string::npos &&
      authority.find_first_not_of("0123456789", colon + 1) == std::string::npos)
    port = authority.substr(colon + 1);
  // A lookup cannot be interrupted: in a thread of its own, left behind when it takes too long.
  const std::string address = within<std::string>(limits().lookup_s, [host] { return ipv4_of(host); }, go_on);
  return address.empty() ? "" : host + ":" + port + ":" + address;
}

void fetch_curl(const FetchRequest &req) {
  Curl &c = curl();
  if (!c.why_not.empty()) {
    nlohmann::json d = {{"url", req.url}, {"offline", "depz engines install --from <archive>"}};
    if (!c.version.empty()) d["libcurl"] = c.version;
    throw EngineError(DEPZ_E_UNAVAILABLE, c.why_not, d);
  }
  CURL *h = c.easy_init();
  if (h == nullptr) throw EngineError(DEPZ_E_INTERNAL, "libcurl could not start a transfer");
  Transfer t{&req};
  char error[kCurlErrorSize] = {};
  c.easy_setopt(h, kOptUrl, req.url.c_str());
  c.easy_setopt(h, kOptProtocols, kProtoHttp | kProtoHttps);
  c.easy_setopt(h, kOptRedirProtocols, kProtoHttps);
  set_ca(c, h);
  set_system_proxy(c, h, req.url);
  c.easy_setopt(h, kOptFollowLocation, 1L);
  c.easy_setopt(h, kOptMaxRedirs, static_cast<long>(winhttp::kMaxRedirects));  // libcurl before 8.3: no limit
  c.easy_setopt(h, kOptFailOnError, 1L);
  c.easy_setopt(h, kOptNoSignal, 1L);
  c.easy_setopt(h, kOptConnectTimeoutMs, static_cast<long>(limits().connect_s * 1000));
  // Else libcurl, its time over, still waits for its own lookup's thread: as long as the system asks (30 s
  // on macOS). libcurl before 7.87 does not know the option and waits.
  c.easy_setopt(h, kOptQuickExit, 1L);
  c.easy_setopt(h, kOptLowSpeedLimit, 1L);  // no byte for 60 s: give up (resumable)
  c.easy_setopt(h, kOptLowSpeedTime, 60L);
  c.easy_setopt(h, kOptUserAgent, "depz-engines/1");
  c.easy_setopt(h, kOptErrorBuffer, error);
  c.easy_setopt(h, kOptWriteFunction, &on_data);
  c.easy_setopt(h, kOptWriteData, &t);
  c.easy_setopt(h, kOptNoProgress, 0L);
  c.easy_setopt(h, kOptXferInfoFunction, &on_progress);
  c.easy_setopt(h, kOptXferInfoData, &t);
  if (req.offset > 0) c.easy_setopt(h, kOptResumeFromLarge, static_cast<int64_t>(req.offset));
  CURLcode rc = c.easy_perform(h);
  double looked_up = 0, connected = 0;  // when: 0, never
  const auto reached = [&] {
    c.easy_getinfo(h, kInfoNameLookupTime, &looked_up);
    c.easy_getinfo(h, kInfoConnectTime, &connected);
  };
  reached();
  // No address, or none that answers: once more at once with the IPv4 address, asked for here and given to
  // libcurl. libcurl asks for both kinds (7.81 also when told IPv4 only), and a name server that leaves the
  // question for IPv6 open costs 5 to 15 s a lookup, or the whole answer (a Jetson behind a home router).
  void *given = nullptr;
  if (!t.stopped && t.received == 0 && connected <= 0 &&
      (rc == kCurlCouldntResolveHost || rc == kCurlCouldntConnect || rc == kCurlOperationTimedOut)) {
    const auto go_on = [&] { return !(t.stopped = req.progress && !req.progress(req.offset, 0)); };
    if (const std::string entry = ipv4_entry(req.url, go_on); !entry.empty()) {
      given = c.slist_append(nullptr, entry.c_str());
      c.easy_setopt(h, kOptResolve, given);
      error[0] = 0;
      rc = c.easy_perform(h);
      reached();
      if (looked_up <= 0) looked_up = 1e-6;  // the address was known
    }
  }
  long status = 0;
  c.easy_getinfo(h, kInfoResponseCode, &status);
  c.easy_cleanup(h);
  if (given) c.slist_free_all(given);
  if (t.stopped || rc == kCurlAbortedByCallback)
    throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
  // a server that ignored the Range (its bytes would start again at 0): libcurl stops the
  // transfer itself (CURLE_RANGE_ERROR), or it got through with a 200
  if (req.offset > 0 && (rc == kCurlRangeError || (rc == 0 && status == 200)))
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the server does not resume downloads",
                      {{"url", req.url}, {"http_status", status}});
  if (rc != 0) {
    const bool timed_out = rc == kCurlOperationTimedOut && t.received == 0;
    std::string why = "the download failed";
    if (status == 0) {
      if (rc == kCurlCouldntResolveHost || (timed_out && looked_up <= 0)) why = no_address_text(req.url);
      else if (timed_out && connected > 0) why = no_answer_text(req.url);
      else if (rc == kCurlCouldntResolveProxy || rc == kCurlCouldntConnect || timed_out) why = no_connection_text(req.url);
    }
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why,
                      {{"url", req.url}, {"http_status", status}, {"error", error[0] ? error : c.easy_strerror(rc)}});
  }
}

size_t on_answer(char *p, size_t size, size_t n, void *user) {
  static_cast<std::string *>(user)->append(p, size * n);
  return size * n;
}

Response request_curl(const Request &req) {
  Curl &c = curl();
  if (!c.why_not.empty()) throw RequestFailed(c.why_not);
  CURL *h = c.easy_init();
  if (h == nullptr) throw RequestFailed("libcurl could not start a request");
  void *headers = nullptr;
  for (const auto &[name, value] : req.headers) headers = c.slist_append(headers, (name + ": " + value).c_str());
  headers = c.slist_append(headers, "Expect:");  // the body at once, no 100-continue round trip
  Response out;
  char error[kCurlErrorSize] = {};
  const long ms = std::max(1L, static_cast<long>(req.timeout_s * 1000.0));
  c.easy_setopt(h, kOptUrl, req.url.c_str());
  c.easy_setopt(h, kOptProtocols, kProtoHttp | kProtoHttps);
  c.easy_setopt(h, kOptRedirProtocols, kProtoHttps);
  set_ca(c, h);
  set_system_proxy(c, h, req.url);
  c.easy_setopt(h, kOptFollowLocation, req.method == "GET" ? 1L : 0L);
  c.easy_setopt(h, kOptMaxRedirs, static_cast<long>(winhttp::kMaxRedirects));  // libcurl before 8.3: no limit
  c.easy_setopt(h, kOptNoSignal, 1L);
  c.easy_setopt(h, kOptConnectTimeoutMs, ms);
  c.easy_setopt(h, kOptTimeoutMs, ms);
  c.easy_setopt(h, kOptErrorBuffer, error);
  c.easy_setopt(h, kOptHttpHeader, headers);
  c.easy_setopt(h, kOptWriteFunction, &on_answer);
  c.easy_setopt(h, kOptWriteData, &out.body);
  if (req.has_body) {
    c.easy_setopt(h, kOptPostFieldSizeLarge, static_cast<int64_t>(req.body.size()));
    c.easy_setopt(h, kOptPostFields, req.body.c_str());
  }
  if (req.method != "GET" && !(req.method == "POST" && req.has_body))
    c.easy_setopt(h, kOptCustomRequest, req.method.c_str());
  const CURLcode rc = c.easy_perform(h);
  long status = 0;
  c.easy_getinfo(h, kInfoResponseCode, &status);
  c.easy_cleanup(h);
  c.slist_free_all(headers);
  if (rc != 0) throw RequestFailed(error[0] ? error : c.easy_strerror(rc), rc == kCurlOperationTimedOut);
  out.status = static_cast<int>(status);
  return out;
}
#endif

#if defined(_WIN32)
// ---- WinHTTP -------------------------------------------------------------------------

static_assert(ERROR_WINHTTP_TIMEOUT == 12002 && ERROR_WINHTTP_NAME_NOT_RESOLVED == 12007 &&
              ERROR_WINHTTP_CANNOT_CONNECT == 12029 && ERROR_WINHTTP_SECURE_FAILURE == 12175 &&
              ERROR_WINHTTP_SECURE_INVALID_CA == 12045 && ERROR_WINHTTP_SECURE_CERT_DATE_INVALID == 12037 &&
              ERROR_WINHTTP_SECURE_CERT_CN_INVALID == 12038 && ERROR_WINHTTP_INVALID_URL == 12005 &&
              ERROR_WINHTTP_CONNECTION_ERROR == 12030 && ERROR_WINHTTP_REDIRECT_FAILED == 12156 &&
              ERROR_WINHTTP_AUTODETECTION_FAILED == 12180);

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

struct Internet {  // an HINTERNET that closes
  HINTERNET h = nullptr;
  explicit Internet(HINTERNET x = nullptr) : h(x) {}
  ~Internet() {
    if (h) WinHttpCloseHandle(h);
  }
  Internet(const Internet &) = delete;
  Internet &operator=(const Internet &) = delete;
};

std::wstring wide(const std::string &utf8) {
  if (utf8.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
  return w;
}

std::string narrow(const wchar_t *w, size_t n) {
  if (n == 0) return {};
  const int m = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
  std::string s(static_cast<size_t>(m), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), s.data(), m, nullptr, nullptr);
  return s;
}

[[noreturn]] void failed(const FetchRequest &req, const std::string &url, DWORD err, long status = 0) {
  nlohmann::json d = {{"url", req.url}, {"http_status", status}, {"error", winhttp::error_text(err)}};
  if (url != req.url) d["redirected_to"] = url;
  std::string why = "the download failed";
  if (status == 0) {
    if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) why = no_address_text(url);
    else if (err == ERROR_WINHTTP_CANNOT_CONNECT) why = no_connection_text(url);
    else if (err == ERROR_WINHTTP_TIMEOUT) why = no_answer_text(url);
  }
  throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why, d);
}

std::string header(HINTERNET r, DWORD which) {
  DWORD size = 0;
  WinHttpQueryHeaders(r, which, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &size, WINHTTP_NO_HEADER_INDEX);
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return {};
  std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
  if (!WinHttpQueryHeaders(r, which, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &size, WINHTTP_NO_HEADER_INDEX))
    return {};
  return narrow(buf.data(), size / sizeof(wchar_t));
}

// The environment's proxy on a request: its server, and its user and password when the
// variable names them ("http://user:password@host:port"); 0, else the Windows error.
DWORD set_env_proxy(HINTERNET r, const std::string &proxy) {
  const winhttp::ProxyParts p = winhttp::proxy_parts(proxy);
  std::wstring server = wide(p.server);
  WINHTTP_PROXY_INFO info{WINHTTP_ACCESS_TYPE_NAMED_PROXY, server.data(), nullptr};
  if (!WinHttpSetOption(r, WINHTTP_OPTION_PROXY, &info, sizeof info)) return GetLastError();
  if (!p.user.empty()) {
    std::wstring user = wide(p.user), password = wide(p.password);
    if (!WinHttpSetOption(r, WINHTTP_OPTION_PROXY_USERNAME, user.data(), static_cast<DWORD>(user.size())) ||
        !WinHttpSetOption(r, WINHTTP_OPTION_PROXY_PASSWORD, password.data(), static_cast<DWORD>(password.size())))
      return GetLastError();
  }
  return 0;
}

// The proxy the environment names for this host (libcurl's variables), else "".
std::string env_proxy_for(bool secure, const std::wstring &host) {
  auto env = [](const char *a, const char *b) {
    const char *v = u8::getenv(a);
    if (v == nullptr || *v == 0) v = u8::getenv(b);
    return std::string(v ? v : "");
  };
  return winhttp::env_proxy(secure, narrow(host.c_str(), host.size()), env("https_proxy", "HTTPS_PROXY"),
                            env("http_proxy", "HTTP_PROXY"), env("no_proxy", "NO_PROXY"));
}

// The process's WinHTTP sessions, TLS 1.2 or newer. named == false: the system's automatic proxy.
// named == true: no proxy of the session's own, for requests that name the environment's proxy
// (WINHTTP_OPTION_PROXY on a request of an automatic-proxy session fails with 12011,
// ERROR_WINHTTP_OPTION_NOT_SETTABLE: every request would fail whenever HTTPS_PROXY is set).
HINTERNET session(bool named) {
  static std::once_flag once[2];
  static HINTERNET sessions[2] = {nullptr, nullptr};
  std::call_once(once[named ? 1 : 0], [named] {
    HINTERNET &s = sessions[named ? 1 : 0];
    if (named) {
      s = WinHttpOpen(L"depz-engines/1", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
    } else {
      s = WinHttpOpen(L"depz-engines/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                      WINHTTP_NO_PROXY_BYPASS, 0);
      if (s == nullptr)  // before Windows 8.1: the system's default proxy settings
        s = WinHttpOpen(L"depz-engines/1", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                        WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (s == nullptr) return;
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
      protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;  // a Windows without TLS 1.3
      WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols);
    }
    // name, connect: as the libcurl client's connect timeout; no byte for 60 s: give up
    const int connect_ms = static_cast<int>(limits().connect_s * 1000);
    WinHttpSetTimeouts(s, connect_ms, connect_ms, 30000, 60000);
  });
  return sessions[named ? 1 : 0];
}

// The blocking calls of a download that another thread may stop. The rules are the Deadline's below: the handle
// is closed under a call and not touched after it, and closed once.
class Stop {
 public:
  template <class Call>
  BOOL call(Internet &r, const std::string &url, Call &&f) {
    {
      const std::lock_guard<std::mutex> lock(m_);
      if (stopped_) aborted(url);
      in_call_ = &r;
    }
    const BOOL ok = f();
    const DWORD err = ok ? 0 : GetLastError();
    {
      const std::lock_guard<std::mutex> lock(m_);
      in_call_ = nullptr;
      if (stopped_) aborted(url);
    }
    SetLastError(err);
    return ok;
  }
  void stop() {
    const std::lock_guard<std::mutex> lock(m_);
    stopped_ = true;
    if (in_call_ != nullptr) WinHttpCloseHandle(std::exchange(in_call_->h, nullptr));
  }

 private:
  [[noreturn]] static void aborted(const std::string &url) {
    throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", url}});
  }
  std::mutex m_;
  Internet *in_call_ = nullptr;
  bool stopped_ = false;
};

void fetch_winhttp(const FetchRequest &req, Stop &stop) {
  std::string url = req.url;
  for (int hop = 0;; hop++) {
    const std::wstring wurl = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) failed(req, url, GetLastError());
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (path.empty()) path = L"/";
    // a proxy the environment names (libcurl's variables) before the system's settings
    const std::string proxy = env_proxy_for(secure, host);
    HINTERNET s = session(!proxy.empty());
    if (s == nullptr) failed(req, url, GetLastError());
    Internet connection(WinHttpConnect(s, host.c_str(), parts.nPort, 0));
    if (!connection.h) failed(req, url, GetLastError());
    Internet r(WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
    if (!r.h) failed(req, url, GetLastError());
    if (!proxy.empty()) {
      if (const DWORD err = set_env_proxy(r.h, proxy)) failed(req, url, err);
    }
    // redirects are followed here, to https:// only; the certificate is always checked
    DWORD no_redirects = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(r.h, WINHTTP_OPTION_DISABLE_FEATURE, &no_redirects, sizeof no_redirects);
    std::wstring headers;
    if (req.offset > 0) headers = L"Range: bytes=" + std::to_wstring(req.offset) + L"-\r\n";
    const HINTERNET h = r.h;
    if (!stop.call(r, req.url,
                   [&] {
                     return WinHttpSendRequest(h, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(),
                                               headers.empty() ? 0 : static_cast<DWORD>(-1L), WINHTTP_NO_REQUEST_DATA,
                                               0, 0, 0);
                   }) ||
        !stop.call(r, req.url, [&] { return WinHttpReceiveResponse(h, nullptr); }))
      failed(req, url, GetLastError());
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                             &status, &size, WINHTTP_NO_HEADER_INDEX))
      failed(req, url, GetLastError());
    switch (winhttp::answer_of(static_cast<int>(status), req.offset)) {
      case winhttp::Answer::redirect: {
        const std::string next = winhttp::redirect_target(url, header(r.h, WINHTTP_QUERY_LOCATION));
        if (next.empty() || hop + 1 >= winhttp::kMaxRedirects)
          failed(req, url, ERROR_WINHTTP_REDIRECT_FAILED, static_cast<long>(status));
        url = next;
        continue;
      }
      case winhttp::Answer::http_error:
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the download failed",
                          {{"url", req.url}, {"http_status", status}, {"error", "HTTP " + std::to_string(status)}});
      case winhttp::Answer::no_resume:
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the server does not resume downloads",
                          {{"url", req.url}, {"http_status", status}});
      case winhttp::Answer::bytes:
        break;
    }
    const uint64_t total =
        winhttp::total_of(header(r.h, WINHTTP_QUERY_CONTENT_RANGE), header(r.h, WINHTTP_QUERY_CONTENT_LENGTH), req.offset);
    static thread_local char buf[1 << 16];
    uint64_t done = req.offset;
    for (;;) {
      DWORD n = 0;
      if (!stop.call(r, req.url, [&] { return WinHttpReadData(h, buf, sizeof buf, &n); }))
        failed(req, url, GetLastError(), static_cast<long>(status));
      if (n == 0) break;
      if (!req.sink(buf, n)) throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
      done += n;
      if (req.progress && !req.progress(done, total))
        throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
    }
    if (total > 0 && done != total)  // the connection closed early
      failed(req, url, ERROR_WINHTTP_CONNECTION_ERROR, static_cast<long>(status));
    return;
  }
}

// With somebody to ask: WinHTTP's calls block for up to a minute, so they run on a thread of their own, and this
// one takes the bytes, tells and asks, every progress::kSlice when none come.
void fetch_winhttp_asking(const FetchRequest &req) {
  std::mutex m;
  std::condition_variable changed;
  const void *data = nullptr;  // a piece handed over, until this thread has taken it
  size_t n = 0;
  uint64_t done = req.offset, total = 0;
  bool over = false, refused = false;
  std::exception_ptr error;
  Stop stop;
  FetchRequest inner{req.url, req.offset, {}, {}};
  inner.sink = [&](const void *piece, size_t size) {
    std::unique_lock<std::mutex> lock(m);
    data = piece;
    n = size;
    changed.notify_all();
    changed.wait(lock, [&] { return data == nullptr; });
    return !refused;
  };
  inner.progress = [&](uint64_t, uint64_t of) {  // after a sink: known to the next event
    const std::lock_guard<std::mutex> lock(m);
    total = of;
    return true;
  };
  std::thread worker([&] {
    const depz::threads::Named thread_name(depz::threads::kHttp);
    try {
      fetch_winhttp(inner, stop);
    } catch (...) {
      error = std::current_exception();
    }
    const std::lock_guard<std::mutex> lock(m);
    over = true;
    changed.notify_all();
  });
  std::exception_ptr thrown;  // by the program's function
  bool stopped = false;
  {
    std::unique_lock<std::mutex> lock(m);
    while (!over) {
      const bool news = changed.wait_for(lock, depz::progress::kSlice, [&] { return over || data != nullptr; });
      if (news && data == nullptr) continue;  // over
      const void *const piece = data;
      const size_t size = n;
      const uint64_t of = total;
      lock.unlock();
      bool on = !stopped;
      if (on) {
        try {
          on = piece == nullptr || req.sink(piece, size);
          if (on && piece != nullptr) done += size;
          on = on && req.progress(done, of);
        } catch (...) {
          thrown = std::current_exception();
          on = false;
        }
      }
      if (!on && !stopped) {
        stopped = true;
        stop.stop();
      }
      lock.lock();
      if (piece != nullptr) {
        refused = stopped;
        data = nullptr;
        changed.notify_all();
      }
    }
  }
  worker.join();
  if (thrown) std::rethrow_exception(thrown);
  if (stopped) throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"url", req.url}});
  if (error) std::rethrow_exception(error);
}

[[noreturn]] void not_answered(DWORD err) {
  throw RequestFailed(winhttp::error_text(err), err == ERROR_WINHTTP_TIMEOUT);
}

// The request's whole time, as libcurl's CURLOPT_TIMEOUT_MS: WinHTTP's own timeouts do not end a
// synchronous wait for a server that took the request and does not answer. A watchdog thread ends
// such a wait by closing the request handle (closing it ends the pending call).
// The rules, under one mutex:
// - the watchdog closes the handle only while the request's thread is inside a blocking call
//   (in_call_); otherwise it only marks the time as up;
// - the request's thread starts no call once the time is up, and touches the handle no more after
//   a call during which it was closed: the request fails as a timeout;
// - the handle is closed once: by the watchdog (closed_: the Internet then lets it be) or by the
//   Internet that owns it;
// - the watchdog is joined before the Deadline goes (no thread outlives the request).
class Deadline {
 public:
  Deadline(Internet &r, std::chrono::steady_clock::time_point until) : r_(r), h_(r.h) {
    t_ = std::thread([this, until] {
      const depz::threads::Named thread_name(depz::threads::kHttp);
      std::unique_lock<std::mutex> lock(m_);
      if (cv_.wait_until(lock, until, [this] { return done_; })) return;
      time_up_ = true;
      if (in_call_) {
        WinHttpCloseHandle(h_);
        closed_ = true;
      }
    });
  }
  ~Deadline() {
    {
      std::lock_guard<std::mutex> lock(m_);
      done_ = true;
    }
    cv_.notify_all();
    t_.join();
    if (closed_) r_.h = nullptr;
  }
  // One blocking WinHTTP call on the handle (it returns a BOOL), within the time: throws
  // RequestFailed (a timeout once the time is up, else WinHTTP's own error).
  template <class Call>
  void call(Call &&f) {
    {
      std::lock_guard<std::mutex> lock(m_);
      if (time_up_) not_answered(ERROR_WINHTTP_TIMEOUT);
      in_call_ = true;
    }
    const BOOL ok = f();
    const DWORD err = ok ? 0 : GetLastError();
    bool up = false;
    {
      std::lock_guard<std::mutex> lock(m_);
      in_call_ = false;
      up = closed_;
    }
    if (up) not_answered(ERROR_WINHTTP_TIMEOUT);
    if (!ok) not_answered(err);
  }
  Deadline(const Deadline &) = delete;
  Deadline &operator=(const Deadline &) = delete;

 private:
  Internet &r_;
  const HINTERNET h_;
  std::mutex m_;
  std::condition_variable cv_;
  bool done_ = false, time_up_ = false, in_call_ = false, closed_ = false;
  std::thread t_;
};

// The environment's proxy on the request (fetch_winhttp's rule); its session is session(true).
void env_proxy_on(HINTERNET r, const std::string &proxy) {
  if (proxy.empty()) return;
  if (const DWORD err = set_env_proxy(r, proxy)) not_answered(err);
}

Response request_winhttp(const Request &req) {
  const int ms = std::max(1, static_cast<int>(req.timeout_s * 1000.0));
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  std::string url = req.url;
  for (int hop = 0;; hop++) {
    const std::wstring wurl = wide(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwSchemeLength = parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
        static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) not_answered(GetLastError());
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (path.empty()) path = L"/";
    const std::string proxy = env_proxy_for(secure, host);
    HINTERNET s = session(!proxy.empty());
    if (s == nullptr) not_answered(GetLastError());
    Internet connection(WinHttpConnect(s, host.c_str(), parts.nPort, 0));
    if (!connection.h) not_answered(GetLastError());
    const std::wstring method = wide(req.method);
    Internet r(WinHttpOpenRequest(connection.h, method.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
    if (!r.h) not_answered(GetLastError());
    const HINTERNET h = r.h;
    WinHttpSetTimeouts(h, ms, ms, ms, ms);  // the steps WinHTTP does time out; the whole: the Deadline
    env_proxy_on(h, proxy);
    DWORD no_redirects = WINHTTP_DISABLE_REDIRECTS;  // followed here, for a GET, to https:// only
    WinHttpSetOption(h, WINHTTP_OPTION_DISABLE_FEATURE, &no_redirects, sizeof no_redirects);
    for (const auto &[name, value] : req.headers) {
      const std::wstring line = wide(name + ": " + value);
      if (!WinHttpAddRequestHeaders(h, line.c_str(), static_cast<DWORD>(-1L),
                                    WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE))
        not_answered(GetLastError());
    }
    if (std::chrono::steady_clock::now() >= until) not_answered(ERROR_WINHTTP_TIMEOUT);
    Deadline deadline(r, until);
    const DWORD n = static_cast<DWORD>(req.body.size());
    void *data = req.has_body && n > 0 ? const_cast<char *>(req.body.data()) : WINHTTP_NO_REQUEST_DATA;
    deadline.call([&] {
      return WinHttpSendRequest(h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, data, req.has_body ? n : 0,
                                req.has_body ? n : 0, 0);
    });
    deadline.call([&] { return WinHttpReceiveResponse(h, nullptr); });
    DWORD status = 0, size = sizeof status;
    deadline.call([&] {
      return WinHttpQueryHeaders(h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
    });
    if (req.method == "GET" && winhttp::answer_of(static_cast<int>(status), 0) == winhttp::Answer::redirect) {
      const std::string next = winhttp::redirect_target(url, header(h, WINHTTP_QUERY_LOCATION));
      if (next.empty() || hop + 1 >= winhttp::kMaxRedirects) not_answered(ERROR_WINHTTP_REDIRECT_FAILED);
      url = next;
      continue;
    }
    Response out;
    out.status = static_cast<int>(status);
    char buf[1 << 14];
    for (;;) {
      DWORD got = 0;
      deadline.call([&] { return WinHttpReadData(h, buf, sizeof buf, &got); });
      if (got == 0) break;
      out.body.append(buf, got);
    }
    return out;
  }
}
#endif

}  // namespace

// The host of an http(s) URL, lower case, without its port or brackets.
static std::string url_host(const std::string &url) {
  const size_t start = url.find("://");
  if (start == std::string::npos) return "";
  std::string rest = url.substr(start + 3);
  rest = rest.substr(0, rest.find_first_of("/?#"));
  if (const size_t at = rest.rfind('@'); at != std::string::npos) rest = rest.substr(at + 1);
  std::string host;
  if (!rest.empty() && rest[0] == '[') {
    host = rest.substr(1, rest.find(']') == std::string::npos ? std::string::npos : rest.find(']') - 1);
  } else {
    host = rest.substr(0, rest.find(':'));
  }
  for (char &c : host) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return host;
}

std::string no_connection_text(const std::string &url) {
  const std::string host = url_host(url);
  auto env = [](const char *a, const char *b) {
    const char *v = u8::getenv(a);
    if (v == nullptr || *v == 0) v = u8::getenv(b);
    return std::string(v ? v : "");
  };
  std::string proxy = winhttp::env_proxy(url.rfind("https://", 0) == 0, host, env("https_proxy", "HTTPS_PROXY"),
                                         env("http_proxy", "HTTP_PROXY"), env("no_proxy", "NO_PROXY"));
#if defined(__APPLE__) && !DEPZ_NET_IOS
  if (proxy.empty()) {
    const macos::SystemProxy system = macos::system_proxy(url);
    if (system.proxy.empty() && system.script)
      return kNoConnection + host + " (the system's proxy script is not read: set HTTPS_PROXY)";
    if (const size_t at = system.proxy.find("://"); at != std::string::npos) proxy = system.proxy.substr(at + 3);
  }
#endif
  if (const size_t at = proxy.rfind('@'); at != std::string::npos) proxy.erase(0, at + 1);  // no user, password
  return kNoConnection + host + (proxy.empty() ? std::string() : " (proxy " + proxy + ")");
}

std::string no_address_text(const std::string &url) {
  const std::string connection = no_connection_text(url);
  if (connection.find(" (proxy ") != std::string::npos) return connection;  // the proxy looks the name up, or is not found
  return kNoAddress + url_host(url) + " was not found (no internet connection, or the name server does not answer)";
}

namespace {
const char kNoAnswer[] = " did not answer in time";
}

std::string no_answer_text(const std::string &url) { return url_host(url) + kNoAnswer; }

bool no_answer(const std::string &why) {
  const std::string end = kNoAnswer;
  return why.size() > end.size() && why.compare(why.size() - end.size(), end.size(), end) == 0;
}

bool nothing_reached(const std::string &why) {
  return why.rfind(kNoConnection, 0) == 0 || why.rfind(kNoAddress, 0) == 0 || no_answer(why);
}

bool is_loopback(const std::string &url) {
  const std::string host = url_host(url);
  return host == "127.0.0.1" || host == "localhost" || host == "::1";
}

// DEPZ_TEST_LOOPBACK_ONLY=1 (every native test's environment, as DEPZ_TEST_SYSFS_ROOT is a
// test's; the repository's conftest.py sets it for the Python tests): a test reaches no site,
// only a server of its own on this machine. The one rule of request() and fetch(): the reason
// an http(s) URL is refused, or "" when it may be asked.
static std::string refused_site(const std::string &url) {
  const char *only = u8::getenv("DEPZ_TEST_LOOPBACK_ONLY");
  if (only == nullptr || std::string(only) != "1") return "";
  if (is_loopback(url)) return "";
  return "a test reaches no site: " + url_host(url) + " (DEPZ_TEST_LOOPBACK_ONLY=1)";
}

void fetch(const FetchRequest &req) {
  if (req.url.rfind("file://", 0) == 0) return fetch_file(req);
  const bool http = req.url.rfind("https://", 0) == 0 || req.url.rfind("http://", 0) == 0;
  if (const std::string why = http ? refused_site(req.url) : std::string(); !why.empty())  // nothing left
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why, {{"url", req.url}, {"http_status", 0}, {"error", why}});
#if defined(_WIN32)
  if (http && req.progress) return fetch_winhttp_asking(req);
  if (http) {
    Stop nobody;
    return fetch_winhttp(req, nobody);
  }
#elif DEPZ_NET_IOS
  if (http) return ios::fetch(req);
#else
  if (http) return fetch_curl(req);
#endif
  throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a URL of a scheme the SDK does not fetch", {{"url", req.url}});
}

Response request(const Request &req) {
  if (req.url.rfind("https://", 0) != 0 && req.url.rfind("http://", 0) != 0)
    throw std::invalid_argument("a URL of a scheme the SDK does not request: " + req.url);
  if (const std::string why = refused_site(req.url); !why.empty()) throw RequestFailed(why);
#if defined(_WIN32)
  if (req.url.rfind("https://", 0) == 0 || req.url.rfind("http://", 0) == 0) return request_winhttp(req);
#elif DEPZ_NET_IOS
  return ios::request(req);
#else
  if (req.url.rfind("https://", 0) == 0 || req.url.rfind("http://", 0) == 0) return request_curl(req);
#endif
  throw std::invalid_argument("a URL of a scheme the SDK does not request: " + req.url);
}

void set_libcurl_soname_for_tests(const std::string &soname) {
  std::lock_guard<std::mutex> lock(g_curl_mutex);
  g_soname_override = soname;
  if (g_curl) {
#if !defined(_WIN32)
    if (g_curl->lib) dlclose(g_curl->lib);
#endif
    delete g_curl;
    g_curl = nullptr;
  }
}

std::string libcurl_version(std::string *why_not) {
  Curl &c = curl();
  if (why_not) *why_not = c.why_not;
  return c.why_not.empty() ? c.version : "";
}

// ---- what the WinHTTP client decides (every system) ---------------------------------

namespace winhttp {

namespace {
struct Named {
  uint32_t code;
  const char *text;
};
// winhttp.h; windows: checked against the header below
constexpr Named kErrors[] = {
    {12001, "ERROR_WINHTTP_OUT_OF_HANDLES: no more handles could be made"},
    {12002, "ERROR_WINHTTP_TIMEOUT: the server did not answer in time"},
    {12004, "ERROR_WINHTTP_INTERNAL_ERROR: WinHTTP failed"},
    {12005, "ERROR_WINHTTP_INVALID_URL: the URL is not valid"},
    {12006, "ERROR_WINHTTP_UNRECOGNIZED_SCHEME: the URL's scheme is not http or https"},
    {12007, "ERROR_WINHTTP_NAME_NOT_RESOLVED: the server's name could not be resolved"},
    {12017, "ERROR_WINHTTP_OPERATION_CANCELLED: the transfer was cancelled"},
    {12029, "ERROR_WINHTTP_CANNOT_CONNECT: the server could not be reached"},
    {12030, "ERROR_WINHTTP_CONNECTION_ERROR: the connection was reset or closed"},
    {12037, "ERROR_WINHTTP_SECURE_CERT_DATE_INVALID: the server's certificate has expired or is not valid yet"},
    {12038, "ERROR_WINHTTP_SECURE_CERT_CN_INVALID: the server's certificate is for another name"},
    {12044, "ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED: the server asks for a client certificate"},
    {12045, "ERROR_WINHTTP_SECURE_INVALID_CA: the server's certificate is not from an authority the system trusts"},
    {12057, "ERROR_WINHTTP_SECURE_CERT_REV_FAILED: the certificate's revocation could not be checked"},
    {12152, "ERROR_WINHTTP_INVALID_SERVER_RESPONSE: the server's answer could not be read"},
    {12156, "ERROR_WINHTTP_REDIRECT_FAILED: a redirect could not be followed"},
    {12166, "ERROR_WINHTTP_BAD_AUTO_PROXY_SCRIPT: the proxy script has an error"},
    {12167, "ERROR_WINHTTP_UNABLE_TO_DOWNLOAD_SCRIPT: the proxy script could not be downloaded"},
    {12169, "ERROR_WINHTTP_SECURE_INVALID_CERT: the server's certificate is not valid"},
    {12170, "ERROR_WINHTTP_SECURE_CERT_REVOKED: the server's certificate has been revoked"},
    {12175, "ERROR_WINHTTP_SECURE_FAILURE: the secure connection failed (the server's certificate or TLS)"},
    {12178, "ERROR_WINHTTP_AUTO_PROXY_SERVICE_ERROR: the proxy could not be found"},
    {12180, "ERROR_WINHTTP_AUTODETECTION_FAILED: the proxy could not be detected"},
};
}  // namespace

std::string error_text(uint32_t code) {
  for (const Named &e : kErrors)
    if (e.code == code) return e.text;
  return "Windows error " + std::to_string(code);
}

Answer answer_of(int status, uint64_t offset) {
  if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) return Answer::redirect;
  if (status == 200) return offset > 0 ? Answer::no_resume : Answer::bytes;
  if (status == 206 && offset > 0) return Answer::bytes;
  return Answer::http_error;
}

namespace {
std::optional<uint64_t> digits(const std::string &s) {
  if (s.empty() || s.size() > 19) return std::nullopt;
  uint64_t v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return std::nullopt;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  return v;
}
std::string trimmed(std::string s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) a++;
  return s.substr(a);
}
}  // namespace

uint64_t total_of(const std::string &content_range, const std::string &content_length, uint64_t offset) {
  const std::string range = trimmed(content_range);
  const size_t slash = range.rfind('/');
  if (slash != std::string::npos)
    if (const auto t = digits(trimmed(range.substr(slash + 1)))) return *t;
  if (const auto n = digits(trimmed(content_length))) return offset + *n;
  return 0;
}

std::string redirect_target(const std::string &from, const std::string &location) {
  const std::string loc = trimmed(location);
  auto lower_prefix = [](const std::string &s, const char *p) {
    for (size_t i = 0; p[i]; i++)
      if (i >= s.size() || std::tolower(static_cast<unsigned char>(s[i])) != p[i]) return false;
    return true;
  };
  if (lower_prefix(loc, "https://")) return loc;
  if (loc.find("://") != std::string::npos || loc.empty()) return "";  // another scheme (http:// included)
  if (!lower_prefix(from, "https://")) return "";
  const size_t host_end = from.find('/', 8);
  const std::string origin = from.substr(0, host_end);
  if (loc.rfind("//", 0) == 0) return "https:" + loc;  // scheme-relative
  if (loc[0] == '/') return origin + loc;
  // relative to the current path's folder (the query cut off)
  std::string base = host_end == std::string::npos ? origin + "/" : from;
  const size_t q = base.find_first_of("?#", 8);
  if (q != std::string::npos) base.erase(q);
  base.erase(base.rfind('/') + 1);
  return base + loc;
}

ProxyParts proxy_parts(const std::string &proxy) {
  ProxyParts out;
  const size_t at = proxy.rfind('@');
  if (at == std::string::npos) {
    out.server = proxy;
    return out;
  }
  out.server = proxy.substr(at + 1);
  auto decoded = [](const std::string &v) {
    std::string s;
    for (size_t i = 0; i < v.size(); i++) {
      if (v[i] == '%' && i + 2 < v.size() && std::isxdigit(static_cast<unsigned char>(v[i + 1])) &&
          std::isxdigit(static_cast<unsigned char>(v[i + 2]))) {
        s += static_cast<char>(std::stoi(v.substr(i + 1, 2), nullptr, 16));
        i += 2;
      } else {
        s += v[i];
      }
    }
    return s;
  };
  const std::string info = proxy.substr(0, at);
  const size_t colon = info.find(':');
  out.user = decoded(info.substr(0, colon));
  if (colon != std::string::npos) out.password = decoded(info.substr(colon + 1));
  return out;
}

std::string env_proxy(bool https, const std::string &host, const std::string &https_proxy,
                      const std::string &http_proxy, const std::string &no_proxy) {
  auto lower = [](std::string v) {
    for (char &c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return v;
  };
  const std::string h = lower(host);
  size_t at = 0;
  while (at <= no_proxy.size()) {
    size_t end = no_proxy.find(',', at);
    if (end == std::string::npos) end = no_proxy.size();
    std::string name = lower(trimmed(no_proxy.substr(at, end - at)));
    at = end + 1;
    if (name == "*") return "";
    if (!name.empty() && name[0] == '.') name.erase(0, 1);
    if (name.empty()) continue;
    if (h == name || (h.size() > name.size() && h.compare(h.size() - name.size(), name.size(), name) == 0 &&
                      h[h.size() - name.size() - 1] == '.'))
      return "";
  }
  std::string p = trimmed(https ? https_proxy : http_proxy);
  if (const size_t scheme = p.find("://"); scheme != std::string::npos) p.erase(0, scheme + 3);
  while (!p.empty() && p.back() == '/') p.pop_back();
  return p;
}

}  // namespace winhttp

}  // namespace depz::net
