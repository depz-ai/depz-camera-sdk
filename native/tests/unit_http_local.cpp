// SPDX-License-Identifier: Apache-2.0
//
// The downloads' HTTP stack (src/net/http.cpp) against a local server (http_test_server.hpp),
// on every platform: libcurl on Linux and macOS, WinHTTP on Windows, one contract - a body, a
// resume with Range, a server that ignores the Range, an error status, a transfer cut short
// and resumed, no server, a redirect to http refused, a stop by the sink; then the model
// download (src/models/model_file.cpp) over it: the resolver, the sha256 checked, a wrong file
// refused, an interrupted one fetched again. The engine fetcher's .part resume over http is in
// unit_engines.cpp (Linux: its fake runtimes are ELF).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "engines/errors.hpp"
#include "engines/file_lock.hpp"
#include "engines/not_written.hpp"
#include "engines/sha256.hpp"
#include "fetch_model.hpp"
#include "http_test_server.hpp"
#include "models/model_file.hpp"
#include "net/http.hpp"
#include "zip_of.hpp"
#if !defined(_WIN32)
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <CFNetwork/CFNetwork.h>

#include "net/macos_proxy.hpp"
#endif

namespace fs = std::filesystem;
using depz::engines::EngineError;
using depz::testing::fetch_model;
using depz::testing::Heard;
using depz::testing::HttpTestServer;
using depz::testing::Route;

#if defined(__linux__) && !defined(__ANDROID__)
#include <dlfcn.h>
#include <netdb.h>

#include <atomic>

// A name server that leaves the question for the IPv6 address open, as a Jetson's was: the program's
// own getaddrinfo, which libcurl finds before libc's (the target's ENABLE_EXPORTS). Names under
// .depz-test only: "v4." answers IPv4 alone, "none." nothing, and
// "dead." is a name server that does not answer: the system gives up after two seconds.
static std::atomic<int> g_both{0}, g_v4{0};
extern "C" __attribute__((visibility("default"))) int getaddrinfo(const char *node, const char *service,
                                                                 const struct addrinfo *hints, struct addrinfo **res) {
  static const auto real = reinterpret_cast<int (*)(const char *, const char *, const struct addrinfo *, struct addrinfo **)>(
      dlsym(RTLD_NEXT, "getaddrinfo"));
  const std::string name = node ? node : "";
  if (name.size() < 10 || name.compare(name.size() - 10, 10, ".depz-test") != 0) return real(node, service, hints, res);
  const bool v4 = hints != nullptr && hints->ai_family == AF_INET;
  (v4 ? g_v4 : g_both)++;
  if (name.rfind("dead.", 0) == 0) std::this_thread::sleep_for(std::chrono::seconds(2));
  return v4 && name.rfind("v4.", 0) == 0 ? real("127.0.0.1", service, hints, res) : EAI_AGAIN;
}
#define DEPZ_TEST_NAMES 1
#endif

namespace {

// This host can fetch http:// (Windows: WinHTTP, always; else the system's libcurl).
bool can_fetch_http() {
#if defined(_WIN32)
  return true;
#else
  std::string why;
  return !depz::net::libcurl_version(&why).empty();
#endif
}

#define REQUIRE_HTTP()                                                        \
  do {                                                                        \
    if (!can_fetch_http()) {                                                  \
      MESSAGE("skipped: no libcurl on this host (the offline path is tested)"); \
      return;                                                                 \
    }                                                                         \
  } while (0)

std::string body_of(size_t n, unsigned seed = 7) {
  std::mt19937 rng(seed);
  std::string s(n, '\0');
  for (char &c : s) c = static_cast<char>(rng() & 0xFF);
  return s;
}

struct Got {
  std::string bytes;
  uint64_t last_done = 0, last_total = 0;
};

depz::net::FetchRequest request(const std::string &url, Got &got, uint64_t offset = 0) {
  depz::net::FetchRequest r;
  r.url = url;
  r.offset = offset;
  r.sink = [&got](const void *d, size_t n) {
    got.bytes.append(static_cast<const char *>(d), n);
    return true;
  };
  r.progress = [&got](uint64_t done, uint64_t total) {
    got.last_done = done;
    if (total) got.last_total = total;
    return true;
  };
  return r;
}

template <class F>
EngineError expect_error(F &&f) {
  try {
    f();
  } catch (const EngineError &e) {
    return e;
  }
  FAIL("no error");
  return EngineError(DEPZ_OK, "");
}

struct TempDir {
  fs::path path;
  TempDir() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("depz-http-" + std::to_string(rd()) + std::to_string(rd()));
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

// Sets (value != nullptr) or removes an environment variable; the old value back on scope exit.
class EnvVar {
 public:
  EnvVar(const char *name, const char *value) : name_(name) {
    if (const char *old = std::getenv(name)) old_ = old;
    put(value);
  }
  ~EnvVar() { put(old_ ? old_->c_str() : nullptr); }

 private:
  void put(const char *v) {
#if defined(_WIN32)
    _putenv_s(name_.c_str(), v ? v : "");
#else
    if (v) setenv(name_.c_str(), v, 1);
    else unsetenv(name_.c_str());
#endif
  }
  std::string name_;
  std::optional<std::string> old_;
};

std::string read_file(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

}  // namespace

TEST_CASE("http: a body; a resume with Range gets the rest; the progress knows the total") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const std::string body = body_of(300000);
  s.set("/f.bin", Route{body});
  Got a;
  depz::net::fetch(request(s.url("/f.bin"), a));
  CHECK(a.bytes == body);
  CHECK(a.last_done == body.size());
  CHECK(a.last_total == body.size());
  Got b;
  depz::net::fetch(request(s.url("/f.bin"), b, 1000));
  CHECK(b.bytes == body.substr(1000));
  CHECK(b.last_total == body.size());  // the whole file's size, not the rest's
  const auto reqs = s.requests();
  REQUIRE(reqs.size() == 2);
  CHECK(reqs[0].second.empty());
  CHECK(reqs[1].second == "bytes=1000-");
}

TEST_CASE("http: a server that ignores the Range of a resume is refused (its bytes would start at 0)") {
  REQUIRE_HTTP();
  HttpTestServer s;
  Route r{body_of(5000)};
  r.ignore_range = true;
  s.set("/f.bin", r);
  Got g;
  const EngineError e = expect_error([&] { depz::net::fetch(request(s.url("/f.bin"), g, 100)); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.what()) == "the server does not resume downloads");
  CHECK(e.details().at("http_status") == 200);
}

TEST_CASE("http: an error status is download_failed with the status") {
  REQUIRE_HTTP();
  HttpTestServer s;
  Route r;
  r.status = 403;
  s.set("/forbidden", r);
  Got g;
  for (const auto &[path, status] : {std::pair<const char *, int>{"/missing", 404}, {"/forbidden", 403}}) {
    CAPTURE(path);
    const EngineError e = expect_error([&] { depz::net::fetch(request(s.url(path), g)); });
    CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
    CHECK(e.details().at("http_status") == status);
    CHECK(e.details().at("url") == s.url(path));
    CHECK(std::string(e.what()) == "the download failed");  // a server answered: no "no connection"
  }
  CHECK(g.bytes.empty());  // an error page is never handed on as the file
}

TEST_CASE("http: a transfer cut short is download_failed; resumed from what arrived, it completes") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const std::string body = body_of(200000, 11);
  Route r{body};
  r.cut_after = 70000;
  s.set("/f.bin", r);
  Got g;
  const EngineError e = expect_error([&] { depz::net::fetch(request(s.url("/f.bin"), g)); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(g.bytes.size() <= 70000);
  CHECK(g.bytes == body.substr(0, g.bytes.size()));
  Got rest;
  depz::net::fetch(request(s.url("/f.bin"), rest, g.bytes.size()));
  CHECK(g.bytes + rest.bytes == body);
}

TEST_CASE("http: no server (a refused connection) is download_failed with the reason") {
  REQUIRE_HTTP();
  HttpTestServer alive;  // (Winsock started)
  const uint16_t port = HttpTestServer::closed_port();
  Got g;
  const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/f.bin";
  EnvVar no_http_proxy("HTTP_PROXY", nullptr), no_http_proxy_l("http_proxy", nullptr);
  const EngineError e = expect_error([&] { depz::net::fetch(request(url, g)); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.what()) == "no connection to 127.0.0.1");  // F-mac-08: said, not "the download failed"
  CHECK(e.details().at("url") == url);
  CHECK(e.details().at("http_status") == 0);
  CHECK(e.details().contains("error"));
  CHECK(e.details().at("error").get<std::string>().size() > 0);
}

#if DEPZ_TEST_NAMES
TEST_CASE("http: a name server that answers for IPv4 only: the download goes on with it; no answer at all is said as that") {
  REQUIRE_HTTP();
  EnvVar any_site("DEPZ_TEST_LOOPBACK_ONLY", nullptr);  // the names are this program's own
  EnvVar p1("HTTP_PROXY", nullptr), p2("http_proxy", nullptr), p3("ALL_PROXY", nullptr), p4("all_proxy", nullptr);
  HttpTestServer s;
  s.set("/f.bin", Route{"the file"});
  const std::string at = s.url("/f.bin").substr(std::string("http://127.0.0.1").size());
  g_both = g_v4 = 0;
  {
    Got g;
    depz::net::fetch(request("http://v4.depz-test" + at, g));
    CHECK(g.bytes == "the file");
    CHECK(g_v4 >= 1);
  }
  Got g;
  const EngineError e = expect_error([&] { depz::net::fetch(request("http://none.depz-test" + at, g)); });
  CHECK(std::string(e.what()) ==
        "the address of none.depz-test was not found (no internet connection, or the name server does not answer)");
  CHECK(depz::net::nothing_reached(e.what()));
  CHECK_FALSE(depz::net::no_answer(e.what()));
  CHECK(e.details().at("http_status") == 0);
}
#endif

#if DEPZ_TEST_NAMES
TEST_CASE("model download: a dead name server is given up in time, one that fails for a moment is asked again") {
  REQUIRE_HTTP();
  EnvVar any_site("DEPZ_TEST_LOOPBACK_ONLY", nullptr);
  EnvVar p1("HTTP_PROXY", nullptr), p2("http_proxy", nullptr), p3("ALL_PROXY", nullptr), p4("all_proxy", nullptr);
  struct Waits {  // put back on scope exit
    const depz::net::Limits was = depz::net::limits();
    explicit Waits(depz::net::Limits l) {
      depz::net::limits() = l;
      depz::models::set_retry_delays_for_tests(std::vector<int>(8, 1));
    }
    ~Waits() {
      depz::net::limits() = was;
      depz::models::set_retry_delays_for_tests(depz::models::kModelRetryDelaysMs);
    }
  } waits({0.3, 0.3, 1.0});
  TempDir t;
  depz::models::ModelFile f;
  f.slug = "m";
  f.filename = "m.onnx";
  int again = 0;
  Heard told;
  const auto log = [&](int32_t, const std::string &line) {
    if (line.find("trying again in") != std::string::npos) again++;
  };
  const auto fetch = [&](const std::string &index, Heard *tell) {
    return expect_error([&] { fetch_model(f, (t.path / "m.onnx").string(), tell, index, log); });
  };
  const auto from = std::chrono::steady_clock::now();
  const EngineError dead = fetch("http://dead.depz-test:9", &told);
  const std::chrono::duration<double> took = std::chrono::steady_clock::now() - from;
  CHECK(dead.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(depz::net::nothing_reached(dead.what()));
  CHECK(again <= 2);  // of 8: the time is up, not the tries
  REQUIRE_FALSE(told.done.empty());  // the program knew that it was downloading
  CHECK(told.done.front() == 0);
  const std::string curl = depz::net::libcurl_version();
  if (std::atof(curl.c_str()) >= 7.87) CHECK(took.count() < 2.0);  // no lookup was waited for (older: libcurl's own is)
  again = 0;
  fetch("http://none.depz-test:9", nullptr);  // fails at once: every try is used
  CHECK(again == 8);
  // stopped by the program while a lookup hangs
  Heard asked;
  asked.cancel = [&](const depz_progress_event_t &) { return asked.calls == 3; };
  CHECK(fetch("http://dead.depz-test:9", &asked).code() == DEPZ_E_ABORTED);
}
#endif

TEST_CASE("http: the words for a server that was reached and says nothing") {
  const std::string why = depz::net::no_answer_text("https://depz.ai/x");
  CHECK(why == "depz.ai did not answer in time");
  CHECK(depz::net::no_answer(why));
  CHECK(depz::net::nothing_reached(why));
  CHECK(depz::net::nothing_reached("no connection to depz.ai"));
  CHECK_FALSE(depz::net::nothing_reached("the download failed"));
}

TEST_CASE("http: no connection through a proxy names the proxy, without its user and password (F-mac-08)") {
  REQUIRE_HTTP();
  HttpTestServer alive;  // (Winsock started)
  const std::string port = std::to_string(HttpTestServer::closed_port());
  const std::string proxy = "http://someone:secret@127.0.0.1:" + port;
  EnvVar no_proxy("NO_PROXY", nullptr), no_proxy_l("no_proxy", nullptr);
  EnvVar https_proxy("HTTPS_PROXY", proxy.c_str()), https_proxy_l("https_proxy", proxy.c_str());
  Got g;
  const std::string url = "https://127.0.0.1:" + std::to_string(HttpTestServer::closed_port()) + "/f.bin";
  const EngineError e = expect_error([&] { depz::net::fetch(request(url, g)); });
  INFO(e.details().dump());  // the transport's own error, when the text is not the one asked
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.what()) == "no connection to 127.0.0.1 (proxy 127.0.0.1:" + port + ")");
  CHECK(e.details().at("url") == url);
  CHECK(depz::net::no_connection_text("https://depz.ai/x") == "no connection to depz.ai (proxy 127.0.0.1:" + port + ")");
  {
    EnvVar bypass("NO_PROXY", "depz.ai");
    CHECK(depz::net::no_connection_text("https://depz.ai/x") == "no connection to depz.ai");
  }
}

TEST_CASE("http: a redirect is followed to https only (a redirect to http is refused)") {
  REQUIRE_HTTP();
  HttpTestServer s;
  s.set("/f.bin", Route{"payload"});
  Route r;
  r.location = s.url("/f.bin");
  s.set("/moved", r);
  Got g;
  const EngineError e = expect_error([&] { depz::net::fetch(request(s.url("/moved"), g)); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(g.bytes.empty());
  for (const auto &rq : s.requests()) CHECK(rq.first == "/moved");  // never fetched over http
}

TEST_CASE("http: the sink or the progress stops a transfer: aborted") {
  REQUIRE_HTTP();
  HttpTestServer s;
  s.set("/f.bin", Route{body_of(500000)});
  depz::net::FetchRequest r;
  r.url = s.url("/f.bin");
  size_t seen = 0;
  r.sink = [&](const void *, size_t n) {
    seen += n;
    return seen < 50000;
  };
  CHECK(expect_error([&] { depz::net::fetch(r); }).code() == DEPZ_E_ABORTED);
  r.sink = [](const void *, size_t) { return true; };
  r.progress = [](uint64_t done, uint64_t) { return done < 50000; };
  CHECK(expect_error([&] { depz::net::fetch(r); }).code() == DEPZ_E_ABORTED);
}

TEST_CASE("http: a proxy (HTTPS_PROXY) that cannot be reached fails at once with download_failed, no 60 s wait") {
  REQUIRE_HTTP();
  HttpTestServer alive;  // (Winsock started)
  const std::string proxy = "http://127.0.0.1:" + std::to_string(HttpTestServer::closed_port());
  EnvVar no_proxy("NO_PROXY", nullptr), no_proxy_l("no_proxy", nullptr);
  EnvVar https_proxy("HTTPS_PROXY", proxy.c_str()), https_proxy_l("https_proxy", proxy.c_str());
  EnvVar any_host("DEPZ_TEST_LOOPBACK_ONLY", nullptr);  // else refused before the proxy (which is local; the name does not exist)
  Got g;
  const auto t0 = std::chrono::steady_clock::now();
  const EngineError e = expect_error([&] { depz::net::fetch(request("https://downloads.depz.invalid/x.whl", g)); });
  const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(e.details().at("url") == "https://downloads.depz.invalid/x.whl");
  CHECK(e.details().at("error").get<std::string>().size() > 0);
  CHECK(s < 15.0);
  CHECK(g.bytes.empty());
}

#if defined(__APPLE__)
namespace {

// The system's proxy settings as a test gives them; no proxy variable in the environment.
struct SystemProxySettings {
  EnvVar a{"https_proxy", nullptr}, b{"HTTPS_PROXY", nullptr}, c{"http_proxy", nullptr}, d{"HTTP_PROXY", nullptr},
      e{"all_proxy", nullptr}, f{"ALL_PROXY", nullptr}, g{"no_proxy", nullptr}, h{"NO_PROXY", nullptr};
  CFMutableDictionaryRef settings =
      CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  SystemProxySettings() { depz::net::macos::set_settings_for_tests(settings); }
  ~SystemProxySettings() {
    depz::net::macos::set_settings_for_tests(nullptr);
    CFRelease(settings);
  }
  SystemProxySettings(const SystemProxySettings &) = delete;
  SystemProxySettings &operator=(const SystemProxySettings &) = delete;

  void put(CFStringRef key, int value) {
    CFNumberRef n = CFNumberCreate(nullptr, kCFNumberIntType, &value);
    CFDictionarySetValue(settings, key, n);
    CFRelease(n);
  }
  void put(CFStringRef key, const char *value) {
    CFStringRef s = CFStringCreateWithCString(nullptr, value, kCFStringEncodingUTF8);
    CFDictionarySetValue(settings, key, s);
    CFRelease(s);
  }
  void except(const char *host) {
    CFStringRef s = CFStringCreateWithCString(nullptr, host, kCFStringEncodingUTF8);
    const void *one[] = {s};
    CFArrayRef list = CFArrayCreate(nullptr, one, 1, &kCFTypeArrayCallBacks);
    CFDictionarySetValue(settings, kCFNetworkProxiesExceptionsList, list);
    CFRelease(list);
    CFRelease(s);
  }
};

}  // namespace

TEST_CASE("macOS: the system's proxy for a URL: its exceptions, SOCKS, a script, the environment first") {
  using depz::net::macos::system_proxy;
  SystemProxySettings sys;
  CHECK(system_proxy("https://depz.ai/x").proxy.empty());
  sys.put(kCFNetworkProxiesHTTPSEnable, 1);
  sys.put(kCFNetworkProxiesHTTPSProxy, "proxy.example");
  sys.put(kCFNetworkProxiesHTTPSPort, 3128);
  CHECK(system_proxy("https://depz.ai/x").proxy == "http://proxy.example:3128");
  CHECK(system_proxy("http://depz.ai/x").proxy.empty());  // the proxy of https:// alone
  CHECK(depz::net::no_connection_text("https://depz.ai/x") == "no connection to depz.ai (proxy proxy.example:3128)");
  sys.except("*.depz.ai");
  CHECK(system_proxy("https://models.depz.ai/x").proxy.empty());
  CHECK_FALSE(system_proxy("https://pypi.org/x").proxy.empty());
  {
    EnvVar v("HTTPS_PROXY", "http://other.example:1");
    CHECK(system_proxy("https://pypi.org/x").proxy.empty());  // libcurl reads the variable itself
  }
  {
    EnvVar v("NO_PROXY", "elsewhere.example");
    CHECK(system_proxy("https://pypi.org/x").proxy.empty());
  }
  sys.put(kCFNetworkProxiesHTTPSEnable, 0);
  sys.put(kCFNetworkProxiesSOCKSEnable, 1);
  sys.put(kCFNetworkProxiesSOCKSProxy, "socks.example");
  sys.put(kCFNetworkProxiesSOCKSPort, 1080);
  CHECK(system_proxy("https://pypi.org/x").proxy == "socks5h://socks.example:1080");
  sys.put(kCFNetworkProxiesSOCKSEnable, 0);
  sys.put(kCFNetworkProxiesProxyAutoConfigEnable, 1);
  sys.put(kCFNetworkProxiesProxyAutoConfigURLString, "http://proxy.example/proxy.pac");
  CHECK(system_proxy("https://pypi.org/x").proxy.empty());
  CHECK(system_proxy("https://pypi.org/x").script);
  CHECK(depz::net::no_connection_text("https://pypi.org/x") ==
        "no connection to pypi.org (the system's proxy script is not read: set HTTPS_PROXY)");
}

TEST_CASE("macOS: a download and a request go through the system's proxy") {
  REQUIRE_HTTP();
  HttpTestServer proxy;  // as a proxy of http:// it is asked for the whole URL
  const std::string url = "http://127.0.0.1:" + std::to_string(HttpTestServer::closed_port()) + "/f.bin";
  proxy.set(url, Route{"through the proxy"});
  SystemProxySettings sys;
  const std::string address = proxy.url("");  // http://127.0.0.1:<port>
  sys.put(kCFNetworkProxiesHTTPEnable, 1);
  sys.put(kCFNetworkProxiesHTTPProxy, "127.0.0.1");
  sys.put(kCFNetworkProxiesHTTPPort, std::stoi(address.substr(address.rfind(':') + 1)));
  Got g;
  depz::net::fetch(request(url, g));
  CHECK(g.bytes == "through the proxy");
  depz::net::Request r;
  r.url = url;
  CHECK(depz::net::request(r).body == "through the proxy");
}
#endif

TEST_CASE("models over http: resolved, the sha256 checked, a wrong file refused, an interrupted one fetched again") {
  REQUIRE_HTTP();
  HttpTestServer s;
  TempDir t;
  const std::string body = body_of(120000, 3);
  depz::engines::Sha256 h;
  h.update(body.data(), body.size());
  const std::string sha = h.hex();
  Route good{body};
  good.cut_after = 40000;  // the first answer is cut short
  s.set("/files/model-a", good);
  s.set("/files/model-b", Route{body_of(120000, 4)});  // not the pinned file

  depz::models::ModelFile f;
  f.slug = "model-a";
  f.filename = "a.onnx";
  f.sha256 = sha;
  f.size_bytes = body.size();
  const std::string target = (t.path / "a.onnx").string();
  const std::string index = s.url("/files");
  // tried again by itself: one cut answer does not fail the download
  s.set("/files/model-r", good);
  depz::models::ModelFile again = f;
  again.slug = "model-r";
  depz::models::set_retry_delays_for_tests({0});
  const std::string target_r = (t.path / "r.onnx").string();
  fetch_model(again, target_r, nullptr, index);
  CHECK(read_file(target_r) == body);
  // ... and goes on from the bytes that had arrived
  {
    const auto seen = s.requests();
    CHECK(seen.back().second == "bytes=40000-");
    // a server without Range: from the start, at once
    Route whole = good;
    whole.ignore_range = true;
    s.set("/files/model-w", whole);
    depz::models::ModelFile from_start = f;
    from_start.slug = "model-w";
    const std::string target_w = (t.path / "w.onnx").string();
    fetch_model(from_start, target_w, nullptr, index);
    CHECK(read_file(target_w) == body);
  }
  depz::models::set_retry_delays_for_tests({});
  // the cut answer without another try: download_failed, nothing left in place
  const EngineError cut = expect_error([&] { fetch_model(f, target, nullptr, index); });
  CHECK(cut.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK_FALSE(fs::exists(target));
  // again: the whole file, checked, in place
  Heard heard;
  fetch_model(f, target, &heard, index);
  CHECK(read_file(target) == body);
  CHECK(heard.done.back() == static_cast<int64_t>(body.size()));
  CHECK(depz::models::is_cached(f, target));

  depz::models::ModelFile wrong = f;
  wrong.slug = "model-b";
  wrong.filename = "b.onnx";
  const std::string target_b = (t.path / "b.onnx").string();
  const EngineError bad = expect_error([&] { fetch_model(wrong, target_b, nullptr, index); });
  CHECK(bad.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(bad.what()).find("sha256 mismatch") != std::string::npos);
  CHECK_FALSE(fs::exists(target_b));
  for (const auto &e : fs::directory_iterator(t.path))
    CHECK(e.path().extension() != ".part");  // no partial file left behind

  // through the resolver: {"link": <url>}
  Route link{"{\"link\": \"" + s.url("/files/model-a") + "\"}"};
  s.set("/resolve", link);
  depz::models::set_resolver_url_for_tests(s.url("/resolve"));
  const std::string target_c = (t.path / "c.onnx").string();
  fetch_model(f, target_c, nullptr);
  CHECK(read_file(target_c) == body);
  depz::models::set_resolver_url_for_tests("");
  depz::models::set_retry_delays_for_tests(depz::models::kModelRetryDelaysMs);
}

// ── test_model_download.py: what a program is told when a download goes wrong ─────────────

namespace {

depz::models::ModelFile file_of(const std::string &slug, const std::string &body) {
  depz::engines::Sha256 h;
  h.update(body.data(), body.size());
  depz::models::ModelFile f;
  f.slug = slug;
  f.filename = "model.onnx";
  f.sha256 = h.hex();
  f.size_bytes = body.size();
  return f;
}

// The resolver on the test's server and the waits between tries, put back on scope exit.
struct ModelDownloads {
  ModelDownloads(const std::string &resolver, const std::vector<int> &delays_ms) {
    depz::models::set_resolver_url_for_tests(resolver);
    depz::models::set_retry_delays_for_tests(delays_ms);
  }
  ~ModelDownloads() {
    depz::models::set_resolver_url_for_tests("");
    depz::models::set_retry_delays_for_tests(depz::models::kModelRetryDelaysMs);
  }
};

std::vector<std::string> paths_of(const HttpTestServer &s, size_t from = 0) {
  std::vector<std::string> out;
  const auto all = s.requests();
  for (size_t i = from; i < all.size(); i++) out.push_back(all[i].first);
  return out;
}

size_t parts_in(const fs::path &folder) {
  size_t n = 0;
  for (const auto &e : fs::directory_iterator(folder)) n += e.path().extension() == ".part" ? 1 : 0;
  return n;
}

}  // namespace

TEST_CASE("models: a download another process is making is waited for, and the wait can be stopped") {
  TempDir t;
  const std::string body = body_of(5000, 12);
  const fs::path mirror = t.path / "mirror";
  fs::create_directories(mirror);
  std::ofstream(mirror / "waited", std::ios::binary) << body;
  const std::string folder = mirror.generic_string();
  const std::string index = (folder[0] == '/' ? "file://" : "file:///") + folder;  // Windows: file:///C:/...
  const depz::models::ModelFile f = file_of("waited", body);
  const std::string target = (t.path / "m.onnx").string();
  auto other = std::make_unique<depz::engines::FileLock>(target + ".lock");
  Heard asked;
  asked.cancel = [&](const depz_progress_event_t &) { return asked.calls == 4; };
  const EngineError stopped = expect_error([&] { fetch_model(f, target, &asked, index); });
  CHECK(stopped.code() == DEPZ_E_ABORTED);
  CHECK(asked.calls == 4);
  CHECK(asked.steps == std::vector<std::string>{"download begin", "download waiting_for_other"});
  CHECK_FALSE(fs::exists(target));
  // nobody stops it: it goes on when the other one is done
  std::thread done([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    other.reset();
  });
  fetch_model(f, target, nullptr, index);
  done.join();
  CHECK(read_file(target) == body);
}

TEST_CASE("models over http: a kept link that answers 403 or 404 is resolved again once, a fresh one is not") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings(s.url("/resolve"), {});
  const std::string body = body_of(5000, 11);
  const depz::models::ModelFile f = file_of("some_model", body);
  for (const int status : {403, 404}) {
    CAPTURE(status);
    TempDir t;
    depz::models::set_resolver_url_for_tests(s.url("/resolve"));  // forgets the kept links
    s.set("/old", Route{body});
    s.set("/resolve", Route{"{\"link\": \"" + s.url("/old") + "\"}"});
    fetch_model(f, (t.path / "first.onnx").string(), nullptr);
    // the signed link expired; the registry gives another
    Route expired;
    expired.status = status;
    s.set("/old", expired);
    s.set("/fresh", Route{body});
    s.set("/resolve", Route{"{\"link\": \"" + s.url("/fresh") + "\"}"});
    size_t before = s.requests().size();
    const std::string second = (t.path / "second.onnx").string();
    fetch_model(f, second, nullptr);
    CHECK(read_file(second) == body);
    CHECK(paths_of(s, before) == std::vector<std::string>{"/old", "/resolve?slug=some_model", "/fresh"});
    // the fresh link is the kept one now
    before = s.requests().size();
    fetch_model(f, (t.path / "third.onnx").string(), nullptr);
    CHECK(paths_of(s, before) == std::vector<std::string>{"/fresh"});

    // a link just resolved that answers the same is the answer
    s.set("/resolve-gone", Route{"{\"link\": \"" + s.url("/old") + "\"}"});
    depz::models::set_resolver_url_for_tests(s.url("/resolve-gone"));
    before = s.requests().size();
    const EngineError gone = expect_error([&] { fetch_model(f, (t.path / "gone.onnx").string(), nullptr); });
    CHECK(gone.code() == DEPZ_E_DOWNLOAD_FAILED);
    CHECK(gone.details().at("status") == status);
    CHECK(paths_of(s, before) == std::vector<std::string>{"/resolve-gone?slug=some_model", "/old"});
  }
}

TEST_CASE("models over http: a server's 503 and 429 are tried again after each wait, 403 and 404 are the answer") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {0, 0});
  const depz::models::ModelFile f = file_of("some_model", "the model");
  for (const auto &[status, tries] : std::vector<std::pair<int, size_t>>{{503, 3}, {429, 3}, {403, 1}, {404, 1}}) {
    CAPTURE(status);
    TempDir t;
    Route bad;
    bad.status = status;
    s.set("/files/some_model", bad);
    const size_t before = s.requests().size();
    const EngineError e =
        expect_error([&] { fetch_model(f, (t.path / "model.onnx").string(), nullptr, s.url("/files")); });
    CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
    CHECK(e.details().at("status") == status);
    CHECK(e.details().at("slug") == "some_model");
    CHECK(s.requests().size() - before == tries);
    CHECK_FALSE(fs::exists(t.path / "model.onnx"));
    CHECK(parts_in(t.path) == 0);
  }
}

TEST_CASE("models over http: the resolver's error status and its answer without a link are download_failed") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings(s.url("/resolve"), {});
  TempDir t;
  const depz::models::ModelFile f = file_of("some_model", "x");
  Route missing;
  missing.status = 404;
  s.set("/resolve", missing);
  const EngineError e = expect_error([&] { fetch_model(f, (t.path / "m").string(), nullptr); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(e.details().at("http_status") == 404);
  CHECK(std::string(e.what()).find("some_model") != std::string::npos);
  s.set("/resolve", Route{"{\"nolink\": 1}"});
  CHECK(expect_error([&] { fetch_model(f, (t.path / "m").string(), nullptr); }).code() ==
        DEPZ_E_DOWNLOAD_FAILED);
  // the registry refuses a program that does not say what it is: every request names ours
  s.set("/resolve", Route{"{\"link\": \"" + s.url("/m") + "\"}"});
  s.set("/m", Route{"x"});
  fetch_model(f, (t.path / "m").string(), nullptr);
  for (const auto &r : s.seen()) CHECK(r.header("user-agent").rfind("depz", 0) == 0);
}

TEST_CASE("models over http: two threads that want one file download it once") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  TempDir t;
  const std::string body = body_of(100000, 12);
  const depz::models::ModelFile f = file_of("some_model", body);
  Route slow{body};
  slow.stall_ms = 400;  // the second thread comes while the first one waits for the answer
  s.set("/files/some_model", slow);
  const std::string target = (t.path / "model.onnx").string();
  std::string wrong[2];
  std::vector<std::thread> threads;
  for (std::string &w : wrong)
    threads.emplace_back([&] {
      try {
        fetch_model(f, target, nullptr, s.url("/files"));
      } catch (const std::exception &e) {
        w = e.what();
      }
    });
  for (auto &th : threads) th.join();
  CHECK(wrong[0] == "");
  CHECK(wrong[1] == "");
  CHECK(read_file(target) == body);
  CHECK(s.requests().size() == 1);
  CHECK(parts_in(t.path) == 0);
}

TEST_CASE("model files: the sidecar says what was stored; another file's part stays; a folder that cannot be made is io_error") {
  TempDir t;
  const std::string body = body_of(3000, 13);
  const depz::models::ModelFile f = file_of("some_model", body);
  fs::create_directories(t.path / "mirror");
  std::ofstream(t.path / "mirror" / "some_model", std::ios::binary) << body;
  const std::string mirror = (t.path / "mirror").generic_string();
  const std::string index = (mirror[0] == '/' ? "file://" : "file:///") + mirror;
  const fs::path cache = t.path / "cache";
  fs::create_directories(cache);
  std::ofstream(cache / "model.onnx.part") << "an old leftover";
  std::ofstream(cache / "model.onnx_data.abc123.part") << "another file's live download";
  fetch_model(f, (cache / "model.onnx").string(), nullptr, index);
  CHECK(read_file((cache / "model.onnx.meta.json").string()) ==
        "{\"size\": 3000, \"sha256\": \"" + *f.sha256 + "\", \"slug\": \"some_model\"}");
  CHECK_FALSE(fs::exists(cache / "model.onnx.part"));
  CHECK(fs::exists(cache / "model.onnx_data.abc123.part"));

  std::ofstream(t.path / "models") << "a file where the cache folder should be";
  const EngineError e =
      expect_error([&] { fetch_model(f, (t.path / "models" / "model.onnx").string(), nullptr, index); });
  CHECK(e.code() == DEPZ_E_IO_ERROR);
  CHECK(e.details().at("path").get<std::string>().find("model.onnx") != std::string::npos);
}

// ── what came of a file is kept and gone on from, and never taken for the file ─────────────

namespace {

fs::path part_in(const fs::path &folder) {
  for (const auto &e : fs::directory_iterator(folder))
    if (e.path().extension() == ".part") return e.path();
  return {};
}

}  // namespace

TEST_CASE("models over http: a cut or cancelled download goes on in the next call from what came") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  const std::string body = body_of(9u << 20, 21);
  const depz::models::ModelFile f = file_of("some_model", body);
  TempDir t;
  const std::string target = (t.path / "model.onnx").string(), index = s.url("/files");
  Route cut{body};
  cut.cut_after = 5000000;
  s.set("/files/some_model", cut);
  CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK_FALSE(fs::exists(target));
  CHECK_FALSE(depz::models::is_cached(f, target));
  REQUIRE(parts_in(t.path) == 1);
  CHECK(fs::file_size(part_in(t.path)) == 5000000);
  // cancelled at the first new bytes: they stay too
  Route held{body};
  held.hold_after = 1000000;
  s.set("/files/some_model", held);
  Heard stop;
  stop.cancel = [](const depz_progress_event_t &e) { return e.done > 5000000; };
  CHECK(expect_error([&] { fetch_model(f, target, &stop, index); }).code() == DEPZ_E_ABORTED);
  CHECK(stop.has("download checking"));  // what was there was looked at
  CHECK_FALSE(stop.has("download stopped"));
  const uint64_t have = fs::file_size(part_in(t.path));
  CHECK(have > 5000000);
  CHECK(have < body.size());
  s.set("/files/some_model", Route{body});
  Heard heard;
  fetch_model(f, target, &heard, index);
  CHECK(read_file(target) == body);
  CHECK(s.requests().back().second == "bytes=" + std::to_string(have) + "-");
  CHECK(heard.steps.back() == "download end");
  CHECK(parts_in(t.path) == 0);
}

TEST_CASE("models over http: a damaged part is found out and the file fetched whole; another version's is not used") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  const std::string body = body_of(300000, 22);
  const depz::models::ModelFile f = file_of("some_model", body);
  const std::string index = s.url("/files");
  // damaged: a wrong byte, zeros as a power cut leaves them, too long, whole but wrong
  std::string wrong = body.substr(0, 120000), zeros(150000, '\0'), longer = body + "more", all = body;
  wrong[60000] = static_cast<char>(wrong[60000] ^ 1);
  all[5] = static_cast<char>(all[5] ^ 1);
  for (const std::string &left : {wrong, zeros, longer, all}) {
    CAPTURE(left.size());
    TempDir t;
    const std::string target = (t.path / "model.onnx").string();
    Route cut{body};
    cut.cut_after = 1000;
    s.set("/files/some_model", cut);
    CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
    const fs::path part = part_in(t.path);
    REQUIRE_FALSE(part.empty());
    std::ofstream(part, std::ios::binary | std::ios::trunc) << left;
    fetch_model(f, target, nullptr, index);
    CHECK(read_file(target) == body);
    CHECK(parts_in(t.path) == 0);
  }
  // all of it there and right: nothing is fetched
  TempDir t;
  const std::string target = (t.path / "model.onnx").string();
  Route cut{body};
  cut.cut_after = 1000;
  s.set("/files/some_model", cut);
  CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  std::ofstream(part_in(t.path), std::ios::binary | std::ios::trunc) << body;
  const size_t before = s.requests().size();
  fetch_model(f, target, nullptr, index);
  CHECK(read_file(target) == body);
  CHECK(s.requests().size() == before);
  // a new version of the model under the same name
  const std::string next = body_of(300000, 23);
  const depz::models::ModelFile f2 = file_of("some_model", next);
  fs::remove(target + ".meta.json");
  fs::remove(target);
  s.set("/files/some_model", cut);
  CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  s.set("/files/some_model", Route{next});
  fetch_model(f2, target, nullptr, index);
  CHECK(read_file(target) == next);
  CHECK(s.requests().back().second.empty());  // from its first byte
  CHECK(parts_in(t.path) == 0);
}

TEST_CASE("models over http: a ZIP of which only the file in it has a hash is gone on from too, and that hash decides") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  const std::string member = body_of(3u << 20, 31), zip = depz::testing::zip_of({{"net.onnx", member}});
  depz::models::ModelFile f = file_of("zipped", member);
  f.archive_member = "net.onnx";
  const std::string index = s.url("/files");
  const auto cut_at = [&](const std::string &target, int64_t n) {
    Route cut{zip};
    cut.cut_after = n;
    s.set("/files/zipped", cut);
    CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  };
  {
    TempDir t;
    const std::string target = (t.path / "model.onnx").string();
    cut_at(target, 2000000);
    REQUIRE(parts_in(t.path) == 1);
    fetch_model(f, target, nullptr, index);
    CHECK(read_file(target) == member);
    CHECK(s.requests().back().second == "bytes=2000000-");
    CHECK(parts_in(t.path) == 0);
  }
  {  // cancelled while it is unpacked: all of it is there, the next call asks nobody
    TempDir t;
    const std::string target = (t.path / "model.onnx").string();
    s.set("/files/zipped", Route{zip});
    Heard stop;
    stop.cancel = [](const depz_progress_event_t &e) { return e.detail == DEPZ_PROGRESS_DETAIL_UNPACKING; };
    CHECK(expect_error([&] { fetch_model(f, target, &stop, index); }).code() == DEPZ_E_ABORTED);
    CHECK_FALSE(fs::exists(target));
    const size_t before = s.requests().size();
    fetch_model(f, target, nullptr, index);
    CHECK(read_file(target) == member);
    CHECK(s.requests().size() == before);
  }
  // damaged: a wrong byte, too long, whole but wrong
  std::string wrong = zip.substr(0, 1500000), all = zip;
  wrong[60000] = static_cast<char>(wrong[60000] ^ 1);
  all[60000] = static_cast<char>(all[60000] ^ 1);
  for (const std::string &left : {wrong, zip.substr(0, 1000) + zip, all}) {
    CAPTURE(left.size());
    TempDir t;
    const std::string target = (t.path / "model.onnx").string();
    cut_at(target, 1000);
    std::ofstream(part_in(t.path), std::ios::binary | std::ios::trunc) << left;
    fetch_model(f, target, nullptr, index);
    CHECK(read_file(target) == member);
    CHECK(parts_in(t.path) == 0);
  }
  // another file under the name: refused, and nothing stays; no hash at all: nothing is gone on from
  TempDir t;
  const std::string target = (t.path / "model.onnx").string();
  s.set("/files/zipped", Route{depz::testing::zip_of({{"net.onnx", body_of(3u << 20, 32)}})});
  CHECK(expect_error([&] { fetch_model(f, target, nullptr, index); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(parts_in(t.path) == 0);
  f.sha256.reset();
  cut_at(target, 1000);
  CHECK(parts_in(t.path) == 0);
  CHECK_FALSE(fs::exists(target));
}

TEST_CASE("models: parts nobody wrote to for seven days go, but one a download holds") {
  TempDir t;
  const fs::path dir = t.path / "fam" / "v";
  fs::create_directories(dir);
  const auto old = fs::file_time_type::clock::now() - std::chrono::hours(8 * 24);
  for (const char *name : {"a.onnx.0123456789abcdef.part", "b.onnx.0123456789abcdef.part", "c.onnx.0123456789abcdef.part", "a.onnx"})
    std::ofstream(dir / name) << "x";
  for (const char *name : {"a.onnx.0123456789abcdef.part", "c.onnx.0123456789abcdef.part", "a.onnx"})
    fs::last_write_time(dir / name, old);
  const depz::engines::FileLock held((dir / "c.onnx.lock").string());
  depz::models::remove_old_parts(t.path.string());
  CHECK_FALSE(fs::exists(dir / "a.onnx.0123456789abcdef.part"));
  CHECK(fs::exists(dir / "b.onnx.0123456789abcdef.part"));  // young
  CHECK(fs::exists(dir / "c.onnx.0123456789abcdef.part"));  // held
  CHECK(fs::exists(dir / "a.onnx"));
  depz::models::remove_old_parts((t.path / "none").string());
}

#if !defined(_WIN32)
TEST_CASE("models over http: two processes, one of them killed in the middle: the other goes on from its bytes") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  const std::string body = body_of(6u << 20, 24);
  const depz::models::ModelFile f = file_of("some_model", body);
  TempDir t;
  const std::string target = (t.path / "model.onnx").string(), index = s.url("/files");
  s.set("/files/some_model", Route{body});
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    Heard dies;
    dies.cancel = [](const depz_progress_event_t &e) {
      if (e.done > (2 << 20)) ::kill(::getpid(), SIGKILL);  // as a power cut does, but for the disk's own cache
      return false;
    };
    try {
      fetch_model(f, target, &dies, index);
    } catch (...) {
    }
    _exit(1);
  }
  // meanwhile: the same file wanted here
  while (!fs::exists(target + ".lock")) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  int status = 0;
  std::thread waits([&] { waitpid(pid, &status, 0); });
  Heard heard;
  fetch_model(f, target, &heard, index);
  waits.join();
  CHECK(read_file(target) == body);
  CHECK(depz::models::is_cached(f, target));
  CHECK(parts_in(t.path) == 0);
}
#endif

#if !defined(_WIN32)
// Skipped without a small file system: ctest cli.camera.full_disk (camera_command_trials.py) makes one of 20 MB.
TEST_CASE("model files: a disk too small for the model: the error says so, though the unfinished file is gone again" *
          doctest::skip(std::getenv("DEPZ_TEST_SMALL_DISK") == nullptr)) {
  const char *disk = std::getenv("DEPZ_TEST_SMALL_DISK");
  TempDir t;
  const std::string body = body_of(30u << 20, 15);
  const depz::models::ModelFile f = file_of("big_model", body);
  std::ofstream(t.path / "big_model", std::ios::binary) << body;
  const fs::path cache = fs::path(disk) / "cache";
  try {
    fetch_model(f, (cache / "model.onnx").string(), nullptr, "file://" + t.path.string());
    FAIL("30 MB fitted on 20 MB");
  } catch (const EngineError &e) {
    CHECK(e.code() == DEPZ_E_IO_ERROR);
    CHECK(e.details().value("disk_full", false));
    CHECK(std::string(e.what()) == "the file cannot be written: the disk is full");
  }
  CHECK(parts_in(cache) == 0);
  CHECK(fs::space(disk).available > (15u << 20));
}

TEST_CASE("models over http: a write that fails once, whenever it does, never leaves a file taken for the model") {
  REQUIRE_HTTP();
  HttpTestServer s;
  const ModelDownloads settings("", {});
  // Just over a piece (4 MB), and the lengths around it finely: what fails must be the few bytes stdio still held.
  const std::string body = body_of((4u << 20) + 200000, 41), index = s.url("/files");
  const depz::models::ModelFile f = file_of("some_model", body);
  int failed = 0;
  for (rlim_t at = 4u << 20; at < (4u << 20) + 2000; at += 61) {
    CAPTURE(at);
    TempDir t;
    const std::string target = (t.path / "model.onnx").string();
    Route r(body);  // the first bytes alone: then the piece ends in the middle of a block, as over TLS, and stdio holds some
    r.hold_after = 1001;
    r.hold_ms = 20;
    s.set("/files/some_model", r);
    // A process of its own: one write at this length fails, then there is room again (the signal's answer).
    const pid_t pid = fork();
    if (pid == 0) {
      std::signal(SIGXFSZ, [](int) {
        const rlimit again{RLIM_INFINITY, RLIM_INFINITY};
        setrlimit(RLIMIT_FSIZE, &again);
      });
      const rlimit limit{at, RLIM_INFINITY};
      int rc = 2;
      if (setrlimit(RLIMIT_FSIZE, &limit) == 0) {
        try {
          fetch_model(f, target, nullptr, index);
          rc = read_file(target) == body ? 0 : 3;
        } catch (const EngineError &e) {
          rc = e.code() == DEPZ_E_IO_ERROR && !fs::exists(target) ? 1 : 4;
        } catch (...) {
          rc = 5;
        }
      }
      _exit(rc);
    }
    int status = 0;
    REQUIRE(waitpid(pid, &status, 0) == pid);
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) <= 1);
    failed += WEXITSTATUS(status) == 1 ? 1 : 0;
  }
  CHECK(failed > 0);
}

TEST_CASE("a full disk is said in the details and in the message") {
  using depz::engines::not_written;
  const std::string file = (fs::temp_directory_path() / "x").string();
  const EngineError full = not_written("a file cannot be written", file, ENOSPC);
  CHECK(full.code() == DEPZ_E_IO_ERROR);
  CHECK(full.details().at("disk_full") == true);
  CHECK(std::string(full.what()) == "a file cannot be written: the disk is full");
  const EngineError refused = not_written("a file cannot be written", file, EACCES);
  CHECK_FALSE(refused.details().contains("disk_full"));
  CHECK(refused.details().contains("error"));
  CHECK(std::string(refused.what()) == "a file cannot be written");
  CHECK(not_written("a file cannot be written", "x", 0).details() == nlohmann::json{{"path", "x"}});
}

TEST_CASE("model files: a full disk is io_error, not the network; a new file has the permissions of any new file") {
  TempDir t;
  const std::string body = body_of(200000, 14);
  const depz::models::ModelFile f = file_of("some_model", body);
  fs::create_directories(t.path / "mirror");
  std::ofstream(t.path / "mirror" / "some_model", std::ios::binary) << body;
  const std::string index = "file://" + (t.path / "mirror").string();
  // A process of its own: the limit on a file's size stands for the disk that takes no more bytes.
  const pid_t pid = fork();
  if (pid == 0) {
    std::signal(SIGXFSZ, SIG_IGN);  // the write fails instead (EFBIG)
    const rlimit limit{50000, 50000};
    int rc = 2;
    if (setrlimit(RLIMIT_FSIZE, &limit) == 0) {
      rc = 3;
      try {
        fetch_model(f, (t.path / "full" / "model.onnx").string(), nullptr, index);
      } catch (const EngineError &e) {
        rc = e.code() == DEPZ_E_IO_ERROR ? 0 : 4;
      } catch (...) {
      }
    }
    _exit(rc);
  }
  int status = 0;
  REQUIRE(waitpid(pid, &status, 0) == pid);
  REQUIRE(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
  CHECK_FALSE(fs::exists(t.path / "full" / "model.onnx"));
  CHECK(parts_in(t.path / "full") == 0);

  const mode_t old = umask(022);
  fetch_model(f, (t.path / "shared" / "model.onnx").string(), nullptr, index);
  umask(old);
  for (const char *name : {"model.onnx", "model.onnx.meta.json"}) {
    CAPTURE(name);
    struct stat st {};
    REQUIRE(::stat((t.path / "shared" / name).c_str(), &st) == 0);
    CHECK((st.st_mode & 0777) == 0644);
  }
}
#endif

// net::request (the calibration web API's client: src/calibration/web_client in the closed part):
// a method, the headers given, a body, an answer of any status with its body, a server not
// reached, no answer in time, a redirect followed by a GET only.
TEST_CASE("request: a method, headers and a body; an answer of any status") {
  if (!can_fetch_http()) {
    MESSAGE("skipped: no libcurl on this host");
    return;
  }
  HttpTestServer s;
  Route created{std::string("{\"id\": 7}")};
  created.answer = true;
  created.status = 201;
  s.set("/post", created);
  Route refused{std::string("{\"error\": {\"code\": \"conflict\"}}")};
  refused.answer = true;
  refused.status = 409;
  s.set("/refused", refused);

  depz::net::Request req;
  req.method = "POST";
  req.url = s.url("/post");
  req.headers = {{"Accept", "application/json"}, {"User-Agent", "depzcal"}, {"Content-Type", "application/json"}};
  req.has_body = true;
  req.body = "{\"pitch\": 0.001, \"note\": \"caf\\u00e9\"}";
  const depz::net::Response a = depz::net::request(req);
  CHECK(a.status == 201);
  CHECK(a.body == "{\"id\": 7}");
  auto seen = s.seen();
  REQUIRE(seen.size() == 1);
  CHECK(seen[0].method == "POST");
  CHECK(seen[0].path == "/post");
  CHECK(seen[0].header("user-agent") == "depzcal");
  CHECK(seen[0].header("accept") == "application/json");
  CHECK(seen[0].header("content-type") == "application/json");
  CHECK_FALSE(seen[0].has_header("expect"));
  CHECK(seen[0].body == req.body);

  req.method = "PUT";
  req.url = s.url("/refused");
  const depz::net::Response b = depz::net::request(req);  // 400 and up: an answer, not a failure
  CHECK(b.status == 409);
  CHECK(b.body == "{\"error\": {\"code\": \"conflict\"}}");
  seen = s.seen();
  REQUIRE(seen.size() == 2);
  CHECK(seen[1].method == "PUT");
  CHECK(seen[1].body == req.body);

  depz::net::Request get;
  get.url = s.url("/nothing-here");
  get.headers = {{"Accept", "application/json"}};
  const depz::net::Response c = depz::net::request(get);
  CHECK(c.status == 404);
  seen = s.seen();
  CHECK(seen.back().method == "GET");
  CHECK(seen.back().body.empty());
  CHECK_FALSE(seen.back().has_header("content-type"));
}

TEST_CASE("request: not reached, not answered in time, redirects") {
  if (!can_fetch_http()) {
    MESSAGE("skipped: no libcurl on this host");
    return;
  }
  HttpTestServer s;
  depz::net::Request req;
  req.url = "http://127.0.0.1:" + std::to_string(HttpTestServer::closed_port()) + "/x";
  req.timeout_s = 2;
  CHECK_THROWS_AS(depz::net::request(req), depz::net::RequestFailed);

  Route slow{std::string("{}")};
  slow.answer = true;
  slow.stall_ms = 1500;
  s.set("/slow", slow);
  req.url = s.url("/slow");
  req.timeout_s = 0.5;
  const auto t0 = std::chrono::steady_clock::now();
  try {
    const auto late = depz::net::request(req);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
    FAIL("a stalled server's answer was taken: " << late.status << " after " << took.count() << " ms");
  } catch (const depz::net::RequestFailed &e) {
    CHECK(e.timed_out);
  }
  CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1400));

  // a redirect to http:// is refused for a GET (https:// only); another method gets the 302 itself
  Route moved;
  moved.location = s.url("/elsewhere");
  s.set("/moved", moved);
  req.url = s.url("/moved");
  req.timeout_s = 5;
  CHECK_THROWS_AS(depz::net::request(req), depz::net::RequestFailed);
  req.method = "POST";
  req.has_body = true;
  req.body = "{}";
  CHECK(depz::net::request(req).status == 302);

  CHECK_THROWS_AS(depz::net::request(depz::net::Request{"GET", "ftp://x/y", {}, false, "", 1}),
                  std::invalid_argument);
}

// The tests' rule (CMakeLists.txt gives every test DEPZ_TEST_LOOPBACK_ONLY=1): a request to a site
// is refused before anything leaves this machine; a server of the test's own still answers.
TEST_CASE("request: a test reaches no site (DEPZ_TEST_LOOPBACK_ONLY)") {
  const char *only = std::getenv("DEPZ_TEST_LOOPBACK_ONLY");
  if (only == nullptr || std::string(only) != "1") {
    MESSAGE("skipped: DEPZ_TEST_LOOPBACK_ONLY is not 1 (a tree configured with DEPZ_TESTS_MAY_STORE=1)");
    return;
  }
  for (const char *url : {"https://depz.ai/api/calibration/v2/cameras/RN6AJ4130L/calibrations/1",
                          "http://staging.depz.ai:8080/x", "https://user@depz.ai/x", "http://[2001:db8::1]/x"}) {
    CAPTURE(url);
    depz::net::Request req;
    req.url = url;
    req.timeout_s = 30;
    const auto t0 = std::chrono::steady_clock::now();
    try {
      (void)depz::net::request(req);
      FAIL("a request to a site was made");
    } catch (const depz::net::RequestFailed &e) {
      CHECK(std::string(e.what()).find("a test reaches no site") != std::string::npos);
      CHECK_FALSE(e.timed_out);
    }
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(200));  // nothing was asked
  }
  if (!can_fetch_http()) return;
  HttpTestServer s;
  Route ok{std::string("{}")};
  ok.answer = true;
  s.set("/here", ok);
  depz::net::Request here;
  here.url = s.url("/here");
  CHECK(depz::net::request(here).status == 200);
}

// The same rule for fetch() (the model downloads, the resolver of their links): a site is
// refused before anything leaves this machine, with download_failed and the reason in the
// message and details; the variable set by the test itself (the rule must not depend on the
// runner's environment); a server of the test's own still serves.
TEST_CASE("fetch: a test reaches no site (DEPZ_TEST_LOOPBACK_ONLY)") {
  EnvVar only("DEPZ_TEST_LOOPBACK_ONLY", "1");
  for (const char *url : {"https://depz.ai/api/public/get-model-file-link?slug=x", "http://staging.depz.ai:8080/x",
                          "https://user@depz.ai/x", "http://[2001:db8::1]/x", "https://LOCALHOST.example/x"}) {
    CAPTURE(url);
    Got g;
    const auto t0 = std::chrono::steady_clock::now();
    const EngineError e = expect_error([&] { depz::net::fetch(request(url, g)); });
    CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
    CHECK(std::string(e.what()).find("a test reaches no site") != std::string::npos);
    CHECK(e.details().at("url").get<std::string>() == url);
    CHECK(g.bytes.empty());
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(200));  // nothing was asked
  }
  {
    // the same guard as request(): one rule
    depz::net::Request req;
    req.url = "https://depz.ai/x";
    CHECK_THROWS_AS(depz::net::request(req), depz::net::RequestFailed);
  }
  // a file:// URL is this machine's
  TempDir dir;
  std::ofstream(dir.path / "f.bin", std::ios::binary) << "abc";
  Got file;
  std::string local_path = (dir.path / "f.bin").generic_string();
  if (local_path.empty() || local_path[0] != '/') local_path = "/" + local_path;  // Windows: /C:/...
  depz::net::fetch(request("file://" + local_path, file));
  CHECK(file.bytes == "abc");
  if (!can_fetch_http()) return;
  HttpTestServer s;
  s.set("/f.bin", Route{body_of(1000)});
  Got local;
  depz::net::fetch(request(s.url("/f.bin"), local));
  CHECK(local.bytes == body_of(1000));
  // and without the variable the guard is off (the site itself is not asked here)
  EnvVar off("DEPZ_TEST_LOOPBACK_ONLY", nullptr);
  Got again;
  depz::net::fetch(request(s.url("/f.bin"), again));
  CHECK(again.bytes == body_of(1000));
}

// Answers that come right around the request's time (the WinHTTP watchdog's race: the time runs out
// as the call ends): each request ends as the full answer or as a timeout, within its time, and
// nothing crashes. The server answers one connection at a time, so a stalled one delays the next.
TEST_CASE("request: answers around the deadline end as the answer or as a timeout") {
  if (!can_fetch_http()) {
    MESSAGE("skipped: no libcurl on this host");
    return;
  }
  HttpTestServer s;
  int ok = 0, timed_out = 0;
  for (int i = 0; i < 50; i++) {
    Route edge{std::string("{\"i\": ") + std::to_string(i) + "}"};
    edge.answer = true;
    edge.stall_ms = 50 + 2 * i;  // 50 .. 148 ms around a 100 ms time
    const std::string path = "/edge/" + std::to_string(i);
    s.set(path, edge);
    depz::net::Request req;
    req.method = i % 2 ? "POST" : "GET";
    req.has_body = i % 2 == 1;
    req.body = req.has_body ? "{}" : "";
    req.url = s.url(path);
    req.timeout_s = 0.1;
    const auto t0 = std::chrono::steady_clock::now();
    try {
      const auto r = depz::net::request(req);
      CHECK(r.status == 200);
      CHECK(r.body == edge.body);
      ok++;
    } catch (const depz::net::RequestFailed &e) {
      INFO("request " << i << ": " << e.what());
      CHECK(e.timed_out);
      timed_out++;
    }
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
    INFO("request " << i);
    CHECK(took.count() < 100 + 400);
  }
  MESSAGE(ok << " answered, " << timed_out << " timed out");
  CHECK(ok + timed_out == 50);
  CHECK(timed_out > 0);
}
