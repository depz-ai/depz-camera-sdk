// SPDX-License-Identifier: Apache-2.0
//
// The HTTP stack (src/net/http): what the WinHTTP client decides from a
// response (statuses, sizes, redirects, error codes), on every system; with
// DEPZ_TEST_HTTPS=1 on Windows and Android, the WinHTTP client / the bundled libcurl + mbedTLS
// against the network (reads
// only: a public calibration of a test camera from the website, a PyPI file in
// two parts, a certificate the system does not trust, a name that does not
// resolve). Nothing is written anywhere.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "engines/errors.hpp"
#include "engines/sha256.hpp"
#include "net/http.hpp"

namespace wh = depz::net::winhttp;
using depz::engines::EngineError;

TEST_CASE("winhttp: a response's status - bytes, redirect, HTTP error, a server that does not resume") {
  using wh::Answer;
  CHECK(wh::answer_of(200, 0) == Answer::bytes);
  CHECK(wh::answer_of(206, 4) == Answer::bytes);
  CHECK(wh::answer_of(200, 4) == Answer::no_resume);  // the Range ignored: the bytes start again at 0
  CHECK(wh::answer_of(206, 0) == Answer::http_error);  // a part nobody asked for
  for (int s : {301, 302, 303, 307, 308}) CHECK(wh::answer_of(s, 0) == Answer::redirect);
  for (int s : {204, 304, 400, 403, 404, 416, 500, 503}) CHECK(wh::answer_of(s, 0) == Answer::http_error);
  CHECK(wh::answer_of(416, 10) == Answer::http_error);  // resuming past the end
}

TEST_CASE("winhttp: the total size - Content-Range first, else offset + Content-Length, else unknown") {
  CHECK(wh::total_of("bytes 4-9/10", "6", 4) == 10);
  CHECK(wh::total_of(" bytes 0-99/12345 ", "", 0) == 12345);
  CHECK(wh::total_of("", "11053", 0) == 11053);
  CHECK(wh::total_of("", "100", 50) == 150);
  CHECK(wh::total_of("bytes 4-9/*", "6", 4) == 10);  // the total unknown: the length counts
  CHECK(wh::total_of("", "", 0) == 0);
  CHECK(wh::total_of("", "12x", 0) == 0);
}

TEST_CASE("winhttp: a redirect is followed to https:// only, relative ones resolved") {
  const std::string from = "https://depz.ai/api/calibration/v2/cameras/X/calibrations/1?x=1";
  CHECK(wh::redirect_target(from, "https://cdn.example/a") == "https://cdn.example/a");
  CHECK(wh::redirect_target(from, "HTTPS://cdn.example/a") == "HTTPS://cdn.example/a");
  CHECK(wh::redirect_target(from, "http://cdn.example/a").empty());  // never down to http
  CHECK(wh::redirect_target(from, "ftp://cdn.example/a").empty());
  CHECK(wh::redirect_target(from, "").empty());
  CHECK(wh::redirect_target(from, "/b/c") == "https://depz.ai/b/c");
  CHECK(wh::redirect_target(from, "//other.example/d") == "https://other.example/d");
  CHECK(wh::redirect_target(from, "2") == "https://depz.ai/api/calibration/v2/cameras/X/calibrations/2");
  CHECK(wh::redirect_target("https://depz.ai", "x") == "https://depz.ai/x");
  // from http:// (the first request may be http): absolute https:// only
  CHECK(wh::redirect_target("http://depz.ai/", "https://depz.ai/") == "https://depz.ai/");
  CHECK(wh::redirect_target("http://depz.ai/", "/x").empty());
}

TEST_CASE("winhttp: the error codes are named; another code says its number") {
  CHECK(wh::error_text(12002).rfind("ERROR_WINHTTP_TIMEOUT", 0) == 0);
  CHECK(wh::error_text(12007).rfind("ERROR_WINHTTP_NAME_NOT_RESOLVED", 0) == 0);
  CHECK(wh::error_text(12045).find("authority the system trusts") != std::string::npos);
  CHECK(wh::error_text(12175).find("certificate") != std::string::npos);
  CHECK(wh::error_text(12037).find("expired") != std::string::npos);
  CHECK(wh::error_text(5) == "Windows error 5");
}

TEST_CASE("winhttp: the environment's proxy, by libcurl's rules (https_proxy / http_proxy / no_proxy)") {
  CHECK(wh::env_proxy(true, "pypi.org", "http://proxy.lan:3128/", "", "") == "proxy.lan:3128");
  CHECK(wh::env_proxy(true, "pypi.org", "proxy.lan:3128", "", "") == "proxy.lan:3128");
  CHECK(wh::env_proxy(true, "pypi.org", "", "http://p:1", "") == "");  // http_proxy is not for https://
  CHECK(wh::env_proxy(false, "pypi.org", "http://q:2", "http://p:1", "") == "p:1");
  CHECK(wh::env_proxy(true, "pypi.org", "http://p:1", "", "*") == "");
  CHECK(wh::env_proxy(true, "files.pythonhosted.org", "http://p:1", "", "localhost, .pythonhosted.org") == "");
  CHECK(wh::env_proxy(true, "PyPI.org", "http://p:1", "", "pypi.org") == "");
  CHECK(wh::env_proxy(true, "notpypi.org", "http://p:1", "", "pypi.org") == "p:1");  // not a subdomain
  CHECK(wh::env_proxy(true, "pypi.org", "", "", "") == "");
}

TEST_CASE("winhttp: a proxy's user and password go apart from its server (WinHTTP fails on a server with them)") {
  const auto p = wh::proxy_parts(wh::env_proxy(true, "pypi.org", "http://someone:secret@127.0.0.1:3128/", "", ""));
  CHECK(p.server == "127.0.0.1:3128");
  CHECK(p.user == "someone");
  CHECK(p.password == "secret");
  const auto q = wh::proxy_parts("us%40er:p%3As%25s@proxy.lan:8080");  // percent-encoded, as in a URL
  CHECK(q.server == "proxy.lan:8080");
  CHECK(q.user == "us@er");
  CHECK(q.password == "p:s%s");
  const auto r = wh::proxy_parts("proxy.lan:8080");
  CHECK(r.server == "proxy.lan:8080");
  CHECK(r.user.empty());
  CHECK(r.password.empty());
  CHECK(wh::proxy_parts("only-user@h:1").user == "only-user");
  CHECK(wh::proxy_parts("only-user@h:1").password.empty());
}

TEST_CASE("http: a URL of another scheme is invalid_argument, on every system") {
  depz::net::FetchRequest r;
  r.url = "ftp://example.invalid/x";
  r.sink = [](const void *, size_t) { return true; };
  try {
    depz::net::fetch(r);
    FAIL("fetched an ftp:// URL");
  } catch (const EngineError &e) {
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
  }
}

#if defined(_WIN32) || defined(__ANDROID__)
namespace {
bool live() {
  const char *v = std::getenv("DEPZ_TEST_HTTPS");
  return v != nullptr && std::string(v) == "1";
}

std::string get(const std::string &url, uint64_t offset = 0, uint64_t *total = nullptr) {
  std::string got;
  depz::net::FetchRequest r;
  r.url = url;
  r.offset = offset;
  r.sink = [&](const void *d, size_t n) {
    got.append(static_cast<const char *>(d), n);
    return true;
  };
  r.progress = [&](uint64_t, uint64_t t) {
    if (total) *total = t;
    return true;
  };
  depz::net::fetch(r);
  return got;
}

EngineError failure(const std::string &url, uint64_t offset = 0) {
  try {
    (void)get(url, offset);
  } catch (const EngineError &e) {
    return e;
  }
  FAIL("fetched " << url);
  return EngineError(DEPZ_E_INTERNAL, "unreachable");
}
}  // namespace

TEST_CASE("Windows and Android, the network (DEPZ_TEST_HTTPS=1): WinHTTP / the bundled libcurl reads, refuses, resumes") {
  if (!live()) return;
  std::string why;
#if defined(_WIN32)
  CHECK(depz::net::libcurl_version(&why).empty());
  CHECK(why.find("WinHTTP") != std::string::npos);
#else
  // the libcurl linked in (cmake/AndroidCurl.cmake), on the platform's certificate store
  const std::string version = depz::net::libcurl_version(&why);
  CHECK(why.empty());
  CHECK(version == "8.23.0, bundled (Android)");
#endif

  // a public calibration of a test camera (the website's read API; nothing is written)
  const std::string cal = get("https://depz.ai/api/calibration/v2/cameras/RN8P7C9IN2/calibrations/1");
  const auto doc = nlohmann::json::parse(cal);
  CHECK(doc.at("serial") == "RN8P7C9IN2");
  CHECK(doc.at("number") == 1);
  CHECK(doc.at("calibration").contains("left"));
  MESSAGE("calibration: " << cal.size() << " bytes, format " << doc.at("format"));
  // http:// -> https:// (the site's redirect) is followed
  CHECK(get("http://depz.ai/api/calibration/v2/cameras/RN8P7C9IN2/calibrations/1") == cal);

  // an HTTP error: download_failed with the status
  EngineError e = failure("https://depz.ai/api/calibration/v2/cameras/RN8P7C9IN2/calibrations/999");
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(e.details().at("http_status") == 404);
  // the API ignores a Range: resuming there is refused, never spliced
  e = failure("https://depz.ai/api/calibration/v2/cameras/RN8P7C9IN2/calibrations/1", 10);
  CHECK(std::string(e.what()) == "the server does not resume downloads");

  // a file in two parts (PyPI, which resumes): the same bytes as in one, the total known
  const std::string whl = "https://files.pythonhosted.org/packages/d9/5a/e7c31adbe875f2abbb91bd84cf2dc52d792b5a01506781dbcf25c91daf11/"
                          "six-1.16.0-py2.py3-none-any.whl";
  uint64_t total = 0;
  const std::string whole = get(whl, 0, &total);
  CHECK(whole.size() == 11053);
  CHECK(total == 11053);
  depz::engines::Sha256 h;
  h.update(whole.data(), whole.size());
  CHECK(h.hex() == "8abb2f1d86890a2dfb989f9a77cfcfd3e47c2a354b01111771326f8aa26e0254");
  total = 0;
  const std::string tail = get(whl, 5000, &total);
  CHECK(total == 11053);
  CHECK(whole.substr(0, 5000) + tail == whole);

  // a certificate the system does not trust; a name that does not resolve
  e = failure("https://expired.badssl.com/");
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  MESSAGE("expired certificate: " << e.details().dump());
  CHECK(e.details().at("error").get<std::string>().find("certificate") != std::string::npos);
  e = failure("https://self-signed.badssl.com/");
  MESSAGE("self-signed certificate: " << e.details().dump());
  CHECK(e.details().at("error").get<std::string>().find("certificate") != std::string::npos);
  e = failure("https://depz-test-no-such-host.invalid/x");
  MESSAGE("no such host: " << e.details().dump());
#if defined(_WIN32)
  CHECK(e.details().at("error").get<std::string>().rfind("ERROR_WINHTTP_NAME_NOT_RESOLVED", 0) == 0);
#else
  CHECK(e.details().at("error").get<std::string>().find("resolve") != std::string::npos);
#endif

  // stopped by the sink: aborted
  depz::net::FetchRequest r;
  r.url = whl;
  r.sink = [](const void *, size_t) { return false; };
  try {
    depz::net::fetch(r);
    FAIL("not stopped");
  } catch (const EngineError &x) {
    CHECK(x.code() == DEPZ_E_ABORTED);
  }
}

TEST_CASE("Windows and Android, the network (DEPZ_TEST_HTTPS=1): HTTPS from 8 threads at once") {
  // the SDK's downloads, web reads and uploads run on threads of their own: 8 threads x 4 reads
  // (a PyPI file and the site's calibration, alternately), every one whole and right
  if (!live()) return;
  const std::string whl = "https://files.pythonhosted.org/packages/d9/5a/e7c31adbe875f2abbb91bd84cf2dc52d792b5a01506781dbcf25c91daf11/"
                          "six-1.16.0-py2.py3-none-any.whl";
  const std::string cal = "https://depz.ai/api/calibration/v2/cameras/RN8P7C9IN2/calibrations/1";
  std::mutex m;
  std::vector<std::string> errors;
  int whole = 0;
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; t++) {
    threads.emplace_back([&, t] {
      for (int i = 0; i < 4; i++) {
        const bool wheel = (t + i) % 2 == 0;
        std::string why;
        try {
          const std::string got = get(wheel ? whl : cal);
          if (wheel) {
            depz::engines::Sha256 h;
            h.update(got.data(), got.size());
            if (h.hex() != "8abb2f1d86890a2dfb989f9a77cfcfd3e47c2a354b01111771326f8aa26e0254") why = "the wheel's sha256 differs";
          } else if (nlohmann::json::parse(got).at("serial") != "RN8P7C9IN2") {
            why = "another calibration";
          }
        } catch (const std::exception &e) {
          why = e.what();
          if (const auto *x = dynamic_cast<const EngineError *>(&e)) why += " " + x->details().dump();
        }
        std::lock_guard<std::mutex> lock(m);
        if (why.empty()) whole++;
        else errors.push_back("thread " + std::to_string(t) + " read " + std::to_string(i) + ": " + why);
      }
    });
  }
  for (auto &th : threads) th.join();
  for (const auto &e : errors) MESSAGE(e);
  CHECK(errors.empty());
  CHECK(whole == 32);
}
#endif
