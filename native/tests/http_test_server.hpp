// SPDX-License-Identifier: Apache-2.0
//
// A small HTTP/1.1 server on 127.0.0.1 for the download tests (tests/unit_http_local.cpp,
// tests/unit_engines.cpp) and the web client's (unit_web_client in the closed part): one
// thread, one request per connection (Connection: close). Each path is a Route: a body served
// with Range support, or one of the ways a server goes wrong (a Range ignored, a transfer cut
// short, an error status, a redirect, no answer in time), or an answer as it is (`answer`: the
// web API's JSON with its status). Every request is recorded: method, path, headers, body.
// Portable: POSIX sockets, Winsock on Windows (link ws2_32). Test code only.
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace depz::testing {

#if defined(_WIN32)
using socket_t = SOCKET;
constexpr socket_t kNoSocket = INVALID_SOCKET;
inline void close_socket(socket_t s) { closesocket(s); }
#else
using socket_t = int;
constexpr socket_t kNoSocket = -1;
inline void close_socket(socket_t s) { ::close(s); }
#endif

struct Route {
  Route() = default;
  explicit Route(std::string b) : body(std::move(b)) {}

  std::string body;
  int status = 200;            // an error status: sent with a short text body
  bool ignore_range = false;   // answers a Range with 200 and the whole body
  int64_t cut_after = -1;      // >= 0: sends the headers of the whole answer, then this many bytes, then closes
  int cut_times = 1;           // how many requests are cut (then it serves normally)
  int64_t hold_after = -1;     // >= 0: waits hold_ms after this many bytes
  int hold_ms = 2000;
  std::string location;        // a 302 to this URL
  bool answer = false;         // the status and the body as they are (Content-Type: answer_type)
  std::string answer_type = "application/json";
  int stall_ms = 0;            // waits this long before answering (a server that does not answer in time)
  int drip_ms = 0;             // with `answer`: one byte at a time, so long between two
};

// A request as the server read it.
struct SeenRequest {
  std::string method, path;
  std::vector<std::pair<std::string, std::string>> headers;  // names in lower case, in order
  std::string body;
  std::string header(const std::string &lower_name) const {
    for (const auto &[k, v] : headers)
      if (k == lower_name) return v;
    return "";
  }
  bool has_header(const std::string &lower_name) const {
    for (const auto &kv : headers)
      if (kv.first == lower_name) return true;
    return false;
  }
};

class HttpTestServer {
 public:
  HttpTestServer() {
#if defined(_WIN32)
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    listener_ = ::socket(AF_INET, SOCK_STREAM, 0);
    int yes = 1;
    setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&yes), sizeof yes);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = 0;
    ::bind(listener_, reinterpret_cast<sockaddr *>(&a), sizeof a);
    ::listen(listener_, 16);
    socklen_t len = sizeof a;
    ::getsockname(listener_, reinterpret_cast<sockaddr *>(&a), &len);
    port_ = ntohs(a.sin_port);
    thread_ = std::thread([this] { serve(); });
  }
  ~HttpTestServer() {
    stop_ = true;
    // unblock accept(): one connection of our own
    socket_t s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(port_);
    ::connect(s, reinterpret_cast<sockaddr *>(&a), sizeof a);
    close_socket(s);
    thread_.join();
    close_socket(listener_);
#if defined(_WIN32)
    WSACleanup();
#endif
  }
  HttpTestServer(const HttpTestServer &) = delete;
  HttpTestServer &operator=(const HttpTestServer &) = delete;

  uint16_t port() const { return port_; }
  std::string url(const std::string &path) const { return "http://127.0.0.1:" + std::to_string(port_) + path; }

  void set(const std::string &path, Route r) {
    std::lock_guard<std::mutex> lock(mutex_);
    routes_[path] = std::move(r);
  }
  // What the requests asked for: their paths and Range headers ("" without one), in order.
  std::vector<std::pair<std::string, std::string>> requests() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requests_;
  }

  // Every request in full, in order.
  std::vector<SeenRequest> seen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return seen_;
  }

  // A port where nothing listens (bound, then closed): a refused connection. (Call it while
  // a server lives: Winsock is started.)
  static uint16_t closed_port() {
    socket_t s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(s, reinterpret_cast<sockaddr *>(&a), sizeof a);
    socklen_t len = sizeof a;
    ::getsockname(s, reinterpret_cast<sockaddr *>(&a), &len);
    close_socket(s);
    return ntohs(a.sin_port);
  }

 private:
  void serve() {
    while (!stop_) {
      socket_t c = ::accept(listener_, nullptr, nullptr);
      if (c == kNoSocket) continue;
#if defined(SO_NOSIGPIPE)
      int one = 1;
      setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
      if (stop_) {
        close_socket(c);
        break;
      }
      handle(c);
      close_socket(c);
    }
  }

  static void send_all(socket_t c, const char *p, size_t n) {
    while (n > 0) {
#if defined(MSG_NOSIGNAL)
      const int flags = MSG_NOSIGNAL;  // a client that hung up: no SIGPIPE
#else
      const int flags = 0;  // macOS: SO_NOSIGPIPE on the socket (serve())
#endif
      const auto k = ::send(c, p, static_cast<int>(n), flags);
      if (k <= 0) return;
      p += k;
      n -= static_cast<size_t>(k);
    }
  }

  void handle(socket_t c) {
    std::string head;
    char buf[4096];
    while (head.find("\r\n\r\n") == std::string::npos && head.size() < 65536) {
      const auto k = ::recv(c, buf, sizeof buf, 0);
      if (k <= 0) return;
      head.append(buf, static_cast<size_t>(k));
    }
    const size_t sp1 = head.find(' '), sp2 = head.find(' ', sp1 + 1);
    SeenRequest seen;
    seen.method = head.substr(0, sp1);
    std::string path = head.substr(sp1 + 1, sp2 - sp1 - 1);
    seen.path = path;
    std::string range;
    size_t content_length = 0;
    for (size_t at = head.find("\r\n"); at != std::string::npos && at + 2 < head.size();) {
      const size_t end = head.find("\r\n", at + 2);
      const std::string line = head.substr(at + 2, end - at - 2);
      at = end;
      if (line.empty()) break;
      const size_t colon = line.find(':');
      std::string name = line.substr(0, colon), value = colon == std::string::npos ? "" : line.substr(colon + 1);
      for (char &ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      while (!value.empty() && value[0] == ' ') value.erase(0, 1);
      if (name == "range") range = value;
      if (name == "content-length") content_length = static_cast<size_t>(std::stoull(value));
      seen.headers.emplace_back(name, value);
    }
    const size_t body_at = head.find("\r\n\r\n") + 4;
    seen.body = head.substr(body_at);
    while (seen.body.size() < content_length) {
      const auto k = ::recv(c, buf, sizeof buf, 0);
      if (k <= 0) break;
      seen.body.append(buf, static_cast<size_t>(k));
    }
    Route r;
    bool found;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      requests_.emplace_back(path, range);
      seen_.push_back(seen);
      auto it = routes_.find(path.substr(0, path.find('?')));  // routed without the query
      found = it != routes_.end();
      if (found) {
        r = it->second;
        if (it->second.cut_after >= 0 && --it->second.cut_times <= 0) it->second.cut_after = -1;
      }
    }
    std::string out;
    if (found && r.stall_ms > 0) {
      for (int waited = 0; waited < r.stall_ms && !stop_; waited += 10)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (found && r.answer) {
      out = "HTTP/1.1 " + std::to_string(r.status) + " Answer\r\nContent-Type: " + r.answer_type +
            "\r\nContent-Length: " + std::to_string(r.body.size()) + "\r\nConnection: close\r\n\r\n" + r.body;
      if (r.drip_ms > 0) {
        for (size_t i = 0; i < out.size() && !stop_; i++) {
          send_all(c, out.data() + i, 1);
          std::this_thread::sleep_for(std::chrono::milliseconds(r.drip_ms));
        }
        return;
      }
      send_all(c, out.data(), out.size());
      return;
    }
    if (!found || r.status >= 400) {
      const int status = found ? r.status : 404;
      const std::string text = "error " + std::to_string(status);
      out = "HTTP/1.1 " + std::to_string(status) + " Error\r\nContent-Length: " + std::to_string(text.size()) +
            "\r\nConnection: close\r\n\r\n" + text;
      send_all(c, out.data(), out.size());
      return;
    }
    if (!r.location.empty()) {
      out = "HTTP/1.1 302 Found\r\nLocation: " + r.location + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      send_all(c, out.data(), out.size());
      return;
    }
    uint64_t from = 0;
    if (!range.empty() && !r.ignore_range && range.rfind("bytes=", 0) == 0) from = std::stoull(range.substr(6));
    if (from > r.body.size()) {
      out = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      send_all(c, out.data(), out.size());
      return;
    }
    const std::string part = r.body.substr(static_cast<size_t>(from));
    out = (from > 0 ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n");
    out += "Content-Length: " + std::to_string(part.size()) + "\r\n";
    if (from > 0)
      out += "Content-Range: bytes " + std::to_string(from) + "-" + std::to_string(r.body.size() - 1) + "/" +
             std::to_string(r.body.size()) + "\r\n";
    out += "Accept-Ranges: bytes\r\nConnection: close\r\n\r\n";
    send_all(c, out.data(), out.size());
    const size_t n = r.cut_after >= 0 ? std::min(part.size(), static_cast<size_t>(r.cut_after)) : part.size();
    const size_t first = r.hold_after >= 0 ? std::min(n, static_cast<size_t>(r.hold_after)) : n;
    send_all(c, part.data(), first);
    for (int waited = 0; first < n && waited < r.hold_ms && !stop_; waited += 10)
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    send_all(c, part.data() + first, n - first);
  }

  socket_t listener_ = kNoSocket;
  uint16_t port_ = 0;
  std::atomic<bool> stop_{false};
  std::thread thread_;
  mutable std::mutex mutex_;
  std::map<std::string, Route> routes_;
  std::vector<std::pair<std::string, std::string>> requests_;
  std::vector<SeenRequest> seen_;
};

}  // namespace depz::testing
