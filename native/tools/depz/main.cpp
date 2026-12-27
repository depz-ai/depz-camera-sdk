// SPDX-License-Identifier: Apache-2.0
//
// depz: the native SDK's command line. The engine fetcher (contracts/sdk/porting.md,
// "Engines"), on the public C API (depz_engines_*), and the SDK's version:
//
//   depz --version | depz version    (prints "depz <version>", exits 0)
//   depz engines list    [options]
//   depz engines install <pack>[,<pack>...] [options]
//   depz engines install --from <archive> [options]
//   depz engines verify  [options]
//   depz engines prune   [options]
//   depz engines pack    <pack>[,<pack>...] --platform <p> -o <archive> [options]
//
// options: --engines-dir <dir>, --index-mirror <base URL or folder> (DEPZ_ENGINE_INDEX),
// --accept-license <id>[,<id>...], --ref-id <id>, --json,
// --yes (accepted; nothing is asked either way).
#include <depz/inference.h>

#include <algorithm>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

int usage(FILE *to) {
  std::fputs(
      "usage: depz --version\n"
      "       depz engines list    [--json]\n"
      "       depz engines install <pack>[,<pack>...]\n"
      "       depz engines install --from <archive>\n"
      "       depz engines verify\n"
      "       depz engines prune\n"
      "       depz engines pack <pack>[,<pack>...] --platform <platform> -o <archive>\n"
      "options: --engines-dir <dir>  --index-mirror <url|folder>  --accept-license <id,...>\n"
      "         --ref-id <id>  --yes\n",
      to);
  return to == stderr ? 2 : 0;
}

int failed(const char *what) {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  std::fprintf(stderr, "depz engines %s: %s (%s)\n", what, e.message, depz_status_name(e.code));
  size_t needed = 0;
  if (depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 2) {
    std::string d(needed, '\0');
    if (depz_last_error_details(d.data(), d.size(), &needed) == DEPZ_OK) std::fprintf(stderr, "  %s\n", d.c_str());
  }
  return 1;
}

// Progress on stderr: one line per tenth of a download.
int32_t on_progress(void *user, const char *stage, int64_t done, int64_t total) {
  int *last = static_cast<int *>(user);
  if (total <= 0) return 0;
  const int tenth = static_cast<int>(done * 10 / total);
  if (tenth != *last) {
    *last = tenth;
    std::fprintf(stderr, "%s: %d%% of %.1f MB\n", stage, tenth * 10, static_cast<double>(total) / 1e6);
  }
  return 0;
}

std::string list_json(const depz_engines_options_t &o) {
  size_t needed = 0;
  depz_engines_list(&o, nullptr, 0, &needed);
  if (needed == 0) return "";
  std::string s(needed, '\0');
  if (depz_engines_list(&o, s.data(), s.size(), &needed) != DEPZ_OK) return "";
  s.resize(needed - 1);
  return s;
}

std::string mb(uint64_t bytes) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.1f MB", static_cast<double>(bytes) / 1e6);
  return buf;
}

// args in UTF-8, as the C API takes them.
int run(const std::vector<std::string> &args) {
  if (args.empty() || args[0] == "-h" || args[0] == "--help") return usage(stdout);
  if (args.size() == 1 && (args[0] == "--version" || args[0] == "version")) {
    std::printf("depz %s\n", depz_version());
    return 0;
  }
  if (args[0] != "engines" || args.size() < 2) return usage(stderr);
  const std::string cmd = args[1];
  std::string engines_dir, mirror, platform, licences, ref_id, from, out;
  std::vector<std::string> positional;
  bool json = false;
  for (size_t i = 2; i < args.size(); i++) {
    const std::string &a = args[i];
    auto value = [&](std::string &dst) {
      if (i + 1 >= args.size()) return false;
      dst = args[++i];
      return true;
    };
    bool ok = true;
    if (a == "--engines-dir") ok = value(engines_dir);
    else if (a == "--index-mirror") ok = value(mirror);
    else if (a == "--platform") ok = value(platform);
    else if (a == "--accept-license") ok = value(licences);
    else if (a == "--ref-id") ok = value(ref_id);
    else if (a == "--from") ok = value(from);
    else if (a == "-o" || a == "--output") ok = value(out);
    else if (a == "--json") json = true;
    else if (a == "--yes") {}
    else if (!a.empty() && a[0] == '-') ok = false;
    else positional.push_back(a);
    if (!ok) return usage(stderr);
  }
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = engines_dir.empty() ? nullptr : engines_dir.c_str();
  o.index_mirror = mirror.empty() ? nullptr : mirror.c_str();
  o.platform = platform.empty() ? nullptr : platform.c_str();
  o.accept_licenses = licences.empty() ? nullptr : licences.c_str();
  o.ref_id = ref_id.empty() ? nullptr : ref_id.c_str();
  int last_tenth = -1;
  std::string packs;
  for (const auto &p : positional) packs += (packs.empty() ? "" : ",") + p;

  if (cmd == "list") {
    const std::string j = list_json(o);
    if (j.empty()) return failed("list");
    if (json) {
      std::printf("%s\n", j.c_str());
      return 0;
    }
    const auto doc = nlohmann::json::parse(j);
    std::printf("engines directory: %s (%s)\n", doc.value("engines_dir", "").c_str(), doc.value("platform", "").c_str());
    for (const auto &p : doc.at("packs")) {
      const char *state = !p.value("offered", false) ? "not offered here" : p.value("installed", false) ? "installed" : "not installed";
      std::printf("  %-12s %-17s download %-9s disk %s\n", p.value("name", "").c_str(), state,
                  mb(p.value("download_size", uint64_t{0})).c_str(), mb(p.value("disk_size", uint64_t{0})).c_str());
    }
    return 0;
  }
  if (cmd == "install") {
    if (!from.empty()) {
      if (!positional.empty()) return usage(stderr);
      return depz_engines_install_from(&o, from.c_str(), on_progress, &last_tenth) == DEPZ_OK ? 0 : failed("install --from");
    }
    if (packs.empty()) return usage(stderr);
    if (depz_engines_install(&o, packs.c_str(), on_progress, &last_tenth) != DEPZ_OK) return failed("install");
    // A pack whose runtime comes with the SDK (bundled) had nothing to install: say so.
    std::vector<std::string> asked;
    for (size_t at = 0; at <= packs.size();) {
      const size_t comma = std::min(packs.find(',', at), packs.size());
      asked.push_back(packs.substr(at, comma - at));
      at = comma + 1;
    }
    const std::string j = list_json(o);
    const nlohmann::json doc = j.empty() ? nlohmann::json::object({{"packs", nlohmann::json::array()}}) : nlohmann::json::parse(j);
    for (const auto &p : doc.at("packs")) {
      if (std::find(asked.begin(), asked.end(), p.value("name", "")) == asked.end()) continue;
      bool bundled = !p.at("components").empty();
      for (const auto &c : p.at("components")) bundled = bundled && c.value("source", "") == "bundled";
      if (bundled) std::printf("%s: its runtime comes with this SDK; nothing to install\n", p.value("name", "").c_str());
    }
    return 0;
  }
  if (cmd == "verify") {
    size_t n = 0;
    if (depz_engines_verify(&o, &n) != DEPZ_OK) return failed("verify");
    std::printf("%zu files match\n", n);
    return 0;
  }
  if (cmd == "prune") {
    size_t n = 0;
    if (depz_engines_prune(&o, &n) != DEPZ_OK) return failed("prune");
    std::printf("%zu components removed\n", n);
    return 0;
  }
  if (cmd == "pack") {
    if (packs.empty() || out.empty()) return usage(stderr);
    return depz_engines_pack(&o, packs.c_str(), out.c_str(), on_progress, &last_tenth) == DEPZ_OK ? 0 : failed("pack");
  }
  return usage(stderr);
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t **argv) {  // main's argv is in the system's code page
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string a(n > 0 ? static_cast<size_t>(n) : 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, a.data(), n, nullptr, nullptr);
    a.pop_back();  // the NUL
    args.push_back(std::move(a));
  }
  return run(args);
}
#else
int main(int argc, char **argv) { return run(std::vector<std::string>(argv + 1, argv + argc)); }
#endif
