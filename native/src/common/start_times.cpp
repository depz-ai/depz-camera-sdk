// SPDX-License-Identifier: Apache-2.0
#include "common/start_times.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

#include "common/read_json.hpp"
#include "common/u8path.hpp"
#include "engines/file_lock.hpp"

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;  // another program's keys stay in their order

namespace depz::start_times {

namespace {

fs::path file_of(const std::string &cache_root) { return u8::path(cache_root) / "start-times.json"; }

json read(const std::string &cache_root) {
  std::ifstream in(file_of(cache_root), std::ios::binary);
  json d = in ? try_read_json<json>(text_of(in)) : json();
  return d.is_object() ? d : json::object();
}

std::string text(const json &t, const char *key) {
  const auto it = t.find(key);
  return it != t.end() && it->is_string() ? it->get<std::string>() : std::string();
}

// The entries' "building" as Python's bool(): a file of the viewer has true or false.
bool building(const json &t) {
  const auto it = t.find("building");
  return it != t.end() && it->is_boolean() && it->get<bool>();
}

bool same_model(const json &t, const Work &w) { return text(t, "family") == w.family && text(t, "variant") == w.variant; }

}  // namespace

Earlier earlier(const std::string &cache_root, const Work &w) {
  Earlier same, other;
  try {
    const json d = read(cache_root);
    const auto list = d.find("prepare");
    if (list == d.end() || !list->is_array()) return {};
    for (const json &t : *list) {
      if (!t.is_object() || text(t, "engine") != w.engine || building(t) != w.building) continue;
      const auto s = t.find("seconds");
      if (s == t.end() || !s->is_number()) continue;
      const double seconds = s->get<double>();
      if (!std::isfinite(seconds) || seconds < 0) continue;
      if (same_model(t, w)) same.seconds = seconds;
      else other = {seconds, true};
    }
  } catch (const std::exception &) {
    return {};
  }
  return same.seconds >= 0 ? same : other;
}

void keep(const std::string &cache_root, const Work &w, double seconds) {
  try {
    if (cache_root.empty() || !(w.building || seconds >= kKeptFromS)) return;
    std::error_code ec;
    fs::create_directories(u8::path(cache_root), ec);
    const std::string target = u8::str(file_of(cache_root));
    const engines::FileLock one_at_a_time(target + ".lock");
    json d = read(cache_root);
    std::vector<json> kept;
    if (const auto list = d.find("prepare"); list != d.end() && list->is_array())
      for (const json &t : *list)
        if (t.is_object()) kept.push_back(t);
    const auto mine = [&](const json &t) {
      return text(t, "engine") == w.engine && same_model(t, w) && building(t) == w.building;
    };
    int count = 1;  // this one
    for (const json &t : kept) count += mine(t) ? 1 : 0;
    for (auto it = kept.begin(); it != kept.end() && count > kKeptTimes;) {
      if (mine(*it)) {
        it = kept.erase(it);
        count--;
      } else {
        ++it;
      }
    }
    kept.push_back({{"engine", w.engine}, {"family", w.family}, {"variant", w.variant}, {"building", w.building},
                    {"seconds", std::round(seconds * 10) / 10}, {"at", static_cast<int64_t>(std::time(nullptr))}});
    if (kept.size() > kKeptAll) kept.erase(kept.begin(), kept.end() - static_cast<std::ptrdiff_t>(kKeptAll));
    d["prepare"] = kept;
#if defined(_WIN32)
    const long pid = _getpid();
#else
    const long pid = static_cast<long>(getpid());
#endif
    const std::string tmp = target + "." + std::to_string(pid) + "." +
                            std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())) + ".part";
    const std::string out = d.dump(1);
    std::FILE *f = u8::fopen(tmp, "wb");
    if (f == nullptr) return;
    const bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    if (std::fclose(f) == 0 && ok) {
      fs::rename(u8::path(tmp), u8::path(target), ec);
      if (!ec) return;
    }
    fs::remove(u8::path(tmp), ec);
  } catch (const std::exception &) {  // the hint is lost, nothing else
  }
}

}  // namespace depz::start_times
