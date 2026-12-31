// SPDX-License-Identifier: Apache-2.0
//
// The native SDK's one HTTP stack: the engine fetcher's and the model downloads
// (fetch) and the calibration web API's requests (request). A small interface over
//   - file:// (our own: the tests and local mirrors; no network),
//   - https:// and http:// through the system's libcurl, loaded at run time
//     by its soname (libcurl.so.4; /usr/lib/libcurl.4.dylib on macOS). Nothing
//     is linked: no TLS library is carried, the system's CA store, proxies
//     (HTTPS_PROXY, https_proxy, NO_PROXY: libcurl's own; on macOS, without
//     them, the system's settings: net/macos_proxy.hpp) and security updates
//     apply (contracts/sdk/porting.md, "HTTP").
//   - iOS: the system's URLSession (net/ios_http.hpp).
//   - Windows: WinHTTP, the system's: its certificate store (validation is
//     never turned off), its automatic proxy (the system's settings, WPAD),
//     TLS 1.2 or newer, redirects to https:// only (porting.md, "N-win:
//     HTTPS on Windows").
// Internal.
#pragma once

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace depz::net {

struct FetchRequest {
  std::string url;
  uint64_t offset = 0;  // resume: the bytes already there (a Range request)
  // Each chunk, in order; false stops the transfer (aborted).
  std::function<bool(const void *data, size_t n)> sink;
  // Bytes done and total (total 0: unknown); false stops (aborted).
  std::function<bool(uint64_t done, uint64_t total)> progress;
};

// The message of a fetch that reached no server: "no connection to <host>", with " (proxy
// <host:port>)" when the environment (winhttp::env_proxy's rule), or on macOS the system's
// settings, name one for the URL (its user and password left out): the name or the proxy's did not resolve, the server or the proxy
// refused or did not answer (libcurl 5, 6, 7, and 28 before an answer; WinHTTP 12007, 12029).
// The details stay the download's (url, http_status 0, error). A request that fetches a model
// says which model and what to do (the reference's _download.NO_CONNECTION, factory
// _not_downloaded; hooks.cpp fetch_plan).
inline constexpr const char *kNoConnection = "no connection to ";
std::string no_connection_text(const std::string &url);

// Two failures that a network which works has too, so that they are not called "no connection":
// the host's address was not found (libcurl 6, or 28 during the lookup; WinHTTP 12007), and a
// server that was reached and said nothing in time (libcurl 28 after the connection; WinHTTP 12002).
// With a proxy the address asked for is the proxy's: no_connection_text then, which names it.
inline constexpr const char *kNoAddress = "the address of ";
std::string no_address_text(const std::string &url);
std::string no_answer_text(const std::string &url);

// why (an EngineError's message) is one of the three: the download reached no answer, so a program
// says it as it is and, but for no_answer_text, what to do without a connection.
bool nothing_reached(const std::string &why);
bool no_answer(const std::string &why);

// The URL names this machine: 127.0.0.1, localhost or ::1.
bool is_loopback(const std::string &url);

// How long a download waits for a server that is not reached, seconds. connect_s: one try's name lookup
// and connection; lookup_s: after that the lookup of the IPv4 address alone (libcurl's systems).
// unreachable_s: a download is not tried again once nothing has been reached for so long - a dead
// name server takes 25 s a try, and the user waits for the message. Tests set shorter ones.
struct Limits {
  double connect_s = 15, lookup_s = 10, unreachable_s = 45;
};
Limits &limits();

// Fetches req.url from req.offset to its end into req.sink. Throws
// depz::engines::EngineError: download_failed (HTTP status, network, a
// certificate the system does not trust), unavailable (no libcurl: the message
// names the package and the offline path; never on Windows), aborted,
// invalid_argument (an unknown scheme), not_found (a file:// that is not there).
void fetch(const FetchRequest &req);

// One request with an answer of any status (the calibration web API's client:
// src/calibration/web_client in the closed part; Python: depz_camera_metadata_codec.io.HttpWebClient over
// urllib). https:// and http:// only, on the same stack as fetch(): the system's libcurl,
// WinHTTP on Windows; the environment's proxy as there.
struct Request {
  std::string method = "GET";  // GET, PUT, POST, ...
  std::string url;
  // Sent as they are, in order ("Accept", "User-Agent", "Content-Type", ...).
  std::vector<std::pair<std::string, std::string>> headers;
  bool has_body = false;
  std::string body;
  // The whole exchange, seconds (urllib's timeout bounds each socket operation; the
  // answers are small, so the whole exchange is bounded here).
  double timeout_s = 10;
};
struct Response {
  int status = 0;
  std::string body;
};
// Not answered: a name that does not resolve, a refused connection, a certificate the
// system does not trust, the timeout, no libcurl (Linux / macOS). what(): why; timed_out: the
// request's time (Request::timeout_s, the whole request) ran out, on libcurl and on WinHTTP alike.
struct RequestFailed : std::runtime_error {
  explicit RequestFailed(const std::string &why, bool timeout = false)
      : std::runtime_error(why), timed_out(timeout) {}
  bool timed_out;
};
// The answer, whatever its status (400 and up included: its body is the server's error
// document). A GET follows redirects (to https:// only, at most kMaxRedirects); any
// other method gets the redirect's own status back (as urllib answers a 307 / 308).
// Throws RequestFailed; std::invalid_argument for a URL that is not http(s)://.
Response request(const Request &req);

// Tests: the libcurl soname to load ("" = the default). A soname that does
// not exist makes https:// unavailable, as on a host without libcurl.
void set_libcurl_soname_for_tests(const std::string &soname);

// The libcurl this process would use: its version ("8.5.0"), or "" with why
// (Windows: none, WinHTTP is used).
std::string libcurl_version(std::string *why_not = nullptr);

// The minimum libcurl: 7.32.0 (CURLOPT_XFERINFOFUNCTION, 2013). Every board
// image checked has 7.81 or newer.
constexpr unsigned kLibcurlMinVersionNum = 0x072000;

// What the WinHTTP client decides from what it is told (plain code: tested on
// every system; the libcurl client gets the same from libcurl).
namespace winhttp {

// The name and meaning of a WinHTTP error code (winhttp.h, 12001-12188):
// "ERROR_WINHTTP_TIMEOUT: the server did not answer in time"; for another code
// "Windows error <code>".
std::string error_text(uint32_t code);

// A response's status for a fetch from `offset`: the bytes (200; 206 when
// resuming), a redirect to follow (301, 302, 303, 307, 308), an HTTP error
// (400 and up, and anything else), a server that ignored the Range (200 when
// resuming: its bytes would start again at 0).
enum class Answer { bytes, redirect, http_error, no_resume };
Answer answer_of(int status, uint64_t offset);

// The total size: from Content-Range ("bytes 4-9/10" -> 10), else offset +
// Content-Length; 0 when neither tells.
uint64_t total_of(const std::string &content_range, const std::string &content_length, uint64_t offset);

// A redirect's target, absolute or relative to `from` (an https:// URL);
// "" when the target is not https:// (refused, as the libcurl client's
// CURLOPT_REDIR_PROTOCOLS).
std::string redirect_target(const std::string &from, const std::string &location);

// The most redirects followed.
constexpr int kMaxRedirects = 10;

// The proxy the environment names for a URL, as libcurl reads it (on Linux and
// macOS the same variables apply): https:// -> https_proxy / HTTPS_PROXY, http:// ->
// http_proxy / HTTP_PROXY; none when the host is in no_proxy / NO_PROXY ("*", or
// a comma-separated list of names, each matching the host and its subdomains).
// Unlike libcurl it reads HTTP_PROXY too, and no all_proxy / ALL_PROXY.
// "host:port" without a scheme ("http://h:3128/" -> "h:3128"); "" for no proxy
// (then the system's settings apply). The values are passed in: plain code,
// tested on every system.
std::string env_proxy(bool https, const std::string &host, const std::string &https_proxy,
                      const std::string &http_proxy, const std::string &no_proxy);

// env_proxy's answer as WinHTTP takes it: the server ("host:port", what WINHTTP_OPTION_PROXY
// names: a user and password in it make every request fail) and the user and password of
// "user:password@host:port", percent-decoded (WINHTTP_OPTION_PROXY_USERNAME / _PASSWORD).
struct ProxyParts {
  std::string server, user, password;
};
ProxyParts proxy_parts(const std::string &proxy);

}  // namespace winhttp

}  // namespace depz::net
