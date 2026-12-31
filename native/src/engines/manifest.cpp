// SPDX-License-Identifier: Apache-2.0
#include "engines/manifest.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <nlohmann/json.hpp>
#include <sstream>

#include "engines/errors.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__GLIBC__) || (defined(__linux__) && !defined(__ANDROID__))
#include <gnu/libc-version.h>
#define DEPZ_HAVE_GLIBC_VERSION 1
#endif

namespace depz::engines {

namespace {

const char kBuiltinManifest[] =
#include "engines/engine_manifest.inc"
    ;

std::vector<std::string> strings(const nlohmann::json &j, const char *key) {
  std::vector<std::string> out;
  if (j.contains(key))
    for (const auto &v : j.at(key)) out.push_back(v.get<std::string>());
  return out;
}

std::string text(const nlohmann::json &j, const char *key) {
  return j.contains(key) && j.at(key).is_string() ? j.at(key).get<std::string>() : std::string();
}

}  // namespace

const Pack *Manifest::pack(const std::string &name) const {
  for (const auto &p : packs)
    if (p.name == name) return &p;
  return nullptr;
}

const Component *Manifest::component(const std::string &name) const {
  for (const auto &c : components)
    if (c.name == name) return &c;
  return nullptr;
}

std::string engine_base_slug(const std::string &slug) {
  const size_t dot = slug.rfind('.');
  if (dot == std::string::npos || dot + 1 == slug.size() || slug.find('-') > dot) return slug;
  for (size_t i = dot + 1; i < slug.size(); i++)
    if (slug[i] < '0' || slug[i] > '9') return slug;
  return slug.substr(0, dot);
}

const Pack *Manifest::pack_of_engine(const std::string &slug) const {
  const std::string base = engine_base_slug(slug);
  for (const auto &p : packs)
    for (const auto &e : p.engines)
      if (e == slug || e == base) return &p;
  return nullptr;
}

std::vector<const Pack *> Manifest::packs_of_engine(const std::string &slug) const {
  const std::string base = engine_base_slug(slug);
  std::vector<const Pack *> out;
  for (const auto &p : packs)
    for (const auto &e : p.engines)
      if (e == slug || e == base) {
        out.push_back(&p);
        break;
      }
  return out;
}

const std::string *Manifest::unpacked_reason(const std::string &slug) const {
  auto it = unpacked.find(engine_base_slug(slug));
  return it == unpacked.end() ? nullptr : &it->second;
}

const std::string *Manifest::platform_unoffered_reason(const std::string &slug, const std::string &platform) const {
  auto it = platform_unoffered.find(engine_base_slug(slug));
  if (it == platform_unoffered.end()) return nullptr;
  const auto &ps = it->second.platforms;
  return std::find(ps.begin(), ps.end(), platform) == ps.end() ? nullptr : &it->second.reason;
}

std::vector<std::string> Manifest::packs_on(const std::string &engine, const std::string &platform) const {
  std::vector<std::string> out;
  for (const Pack *p : packs_of_engine(engine)) {
    bool here = !p->components.empty();
    for (const auto &c : p->components) {
      const Component *k = component(c);
      if (k == nullptr || k->for_platform(platform) == nullptr) {
        here = false;
        break;
      }
    }
    if (here) out.push_back(p->name);
  }
  std::sort(out.begin(), out.end());
  return out;
}

namespace {

constexpr const char *kPacksOpen = "{packs:";

// "a", "a or b", "a, b or c"
std::string one_of(const std::vector<std::string> &names) {
  std::string out;
  for (size_t i = 0; i < names.size(); i++)
    out += (i == 0 ? "" : i + 1 == names.size() ? " or " : ", ") + names[i];
  return out;
}

}  // namespace

std::string Manifest::unpacked_reason_on(const std::string &slug, const std::string &platform) const {
  const std::string *why = unpacked_reason(slug);
  if (why == nullptr) return "";
  std::string out = *why;
  for (size_t at = out.find(kPacksOpen); at != std::string::npos; at = out.find(kPacksOpen, at)) {
    const size_t end = out.find('}', at);
    if (end == std::string::npos) break;
    const size_t from = at + std::char_traits<char>::length(kPacksOpen);
    const std::vector<std::string> names = packs_on(out.substr(from, end - from), platform);
    const std::string text = names.empty() ? "no pack for this platform" : "the " + one_of(names) + " pack";
    out.replace(at, end - at + 1, text);
    at += text.size();
  }
  return out;
}

namespace {

// The engine of a slug: without the device number ("openvino-GPU.1" -> "openvino-GPU").
std::string engine_of(const std::string &slug) {
  const size_t dash = slug.find('-');
  const size_t dot = slug.find('.', dash == std::string::npos ? 0 : dash);
  return dot == std::string::npos ? slug : slug.substr(0, dot);
}

}  // namespace

bool Manifest::is_explicit_only(const std::string &slug) const {
  return std::find(explicit_only.begin(), explicit_only.end(), engine_of(slug)) != explicit_only.end();
}

bool Manifest::is_hidden(const std::string &slug) const {
  return std::find(hidden.begin(), hidden.end(), engine_of(slug)) != hidden.end();
}

int32_t Manifest::class_of(const std::string &slug) const {
  const auto e = engine_class.find(engine_of(slug));
  const auto id = class_ids.find(e == engine_class.end() ? std::string("cpu") : e->second);
  return id == class_ids.end() ? 0 : id->second;
}

std::string Manifest::precisions_of(const std::string &kind, const std::string &slug) const {
  if (kind == "tensorrt") {
    const std::string base = engine_base_slug(slug);
    const size_t dash = base.find('-');
    std::string tail = dash == std::string::npos ? std::string() : base.substr(dash + 1);
    for (char &c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return tail;
  }
  std::string out;
  auto it = precisions.find(engine_base_slug(slug));  // an engine with precisions of its own
  if (it == precisions.end()) it = precisions.find(kind);
  if (it != precisions.end())
    for (const auto &p : it->second) out += (out.empty() ? "" : ",") + p;
  return out;
}

Manifest Manifest::parse(const std::string &json) {
  Manifest m;
  try {
    const auto j = nlohmann::json::parse(json);
    m.order = strings(j, "order");
    m.order_arm = strings(j, "order_arm");
    m.explicit_only = strings(j, "explicit_only");
    m.hidden = strings(j, "hidden");
    if (j.contains("cuda_lines")) {
      m.cuda_default = j.at("cuda_lines").value("default", 0);
      for (const auto &line : j.at("cuda_lines").at("lines")) {
        const int major = line.at("major").get<int>();
        if (line.contains("first_ort_minor")) m.cuda_first_ort_minor[major] = line.at("first_ort_minor").get<int>();
        for (const auto &[os, libs] : line.at("probe_libs").items())
          m.cuda_probe_libs[major][os] = libs.get<std::vector<std::string>>();
        if (line.contains("min_driver"))
          for (const auto &[os, v] : line.at("min_driver").items()) {
            char text[32];
            std::snprintf(text, sizeof text, "%d.%02d", v.at(0).get<int>(), v.at(1).get<int>());
            m.cuda_min_driver[major][os] = text;
          }
      }
    }
    if (j.contains("engine_runtime_min"))
      for (const auto &[engine, need] : j.at("engine_runtime_min").items())
        m.runtime_min[engine] = {need.at("version").get<std::string>(), need.at("reason").get<std::string>()};
    if (j.contains("native_unpacked"))
      for (const auto &[engine, why] : j.at("native_unpacked").items()) m.unpacked[engine] = why.get<std::string>();
    if (j.contains("engine_platform_unoffered"))
      for (const auto &[engine, row] : j.at("engine_platform_unoffered").items())
        m.platform_unoffered[engine] = {strings(row, "platforms"), row.at("reason").get<std::string>()};
    if (j.contains("engine_needs_device"))
      for (const auto &[engine, row] : j.at("engine_needs_device").items()) {
        const nlohmann::json pci = row.value("pci", nlohmann::json::object());
        m.needs_device[engine] = {row.value("device_tree", ""), row.value("nvidia_driver", false), pci.value("vendor", ""),
                                  pci.value("class", ""), row.at("reason").get<std::string>()};
      }
    if (j.contains("engine_classes"))
      for (const auto &c : j.at("engine_classes")) m.class_ids[c.at("name").get<std::string>()] = c.at("id").get<int32_t>();
    if (j.contains("engine_class"))
      for (const auto &[engine, name] : j.at("engine_class").items()) m.engine_class[engine] = name.get<std::string>();
    if (j.contains("engines"))
      for (const auto &e : j.at("engines")) {
        m.precisions[e.at("kind").get<std::string>()] = strings(e, "precisions");
        m.options[e.at("kind").get<std::string>()] = strings(e, "options");
      }
    if (j.contains("engine_precisions"))
      for (const auto &[engine, list] : j.at("engine_precisions").items())
        m.precisions[engine] = list.get<std::vector<std::string>>();
    for (const auto &[name, p] : j.at("packs").items()) {
      Pack pack;
      pack.name = name;
      pack.plugin = p.at("plugin").get<std::string>();
      pack.plugin_build = p.value("plugin_build", std::string());
      pack.engines = strings(p, "engines");
      pack.components = strings(p, "components");
      pack.plugin_links_runtime = p.value("plugin_links_runtime", false);
      pack.cuda = p.value("cuda", 0);
      m.packs.push_back(std::move(pack));
    }
    for (const auto &[name, c] : j.at("components").items()) {
      Component comp;
      comp.name = name;
      comp.kind = c.at("kind").get<std::string>();
      comp.ort_flavour = text(c, "ort_flavour");
      comp.flavour_rank = c.value("flavour_rank", 0);
      comp.serves = strings(c, "serves");
      comp.version = c.at("version").get<std::string>();
      comp.version_definition = text(c, "version_definition");
      comp.version_tag = text(c, "version_tag");
      comp.version_symbol = text(c, "version_symbol");
      comp.version_marker = text(c, "version_marker");
      comp.override_env = text(c, "override_env");
      comp.min_version = c.at("runtime_versions").at("min").get<std::string>();
      comp.max_tested = c.at("runtime_versions").at("max_tested").get<std::string>();
      comp.below = text(c.at("runtime_versions"), "below");
      comp.below_reason = text(c.at("runtime_versions"), "below_reason");
      const auto &lic = c.at("licence");
      comp.licence_id = text(lic, "id");
      comp.licence_url = text(lic, "url");
      comp.licence_acceptance = lic.value("acceptance", false);
      for (const auto &[platform, f] : c.at("platforms").items()) {
        ComponentFile file;
        file.platform = platform;
        file.version = text(f, "version");
        file.source = f.value("source", std::string("download"));
        if (file.source != "download" && file.source != "bundled" && file.source != "system")
          throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a manifest row's source is neither download, bundled nor system",
                            {{"component", comp.name}, {"platform", platform}, {"source", file.source}});
        if (file.source == "download") file.url = f.at("url").get<std::string>();
        else if (f.contains("url"))
          throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a bundled or system manifest row has no url",
                            {{"component", comp.name}, {"platform", platform}});
        file.system_package = text(f, "system_package");
        file.runtime_min = text(f, "runtime_min");
        file.runtime_below = text(f, "runtime_below");
        if (file.system()) {
          // The system's own files: no hash or size to pin; found at system_paths only.
          if (f.contains("sha256") || f.contains("size"))
            throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a system manifest row pins no sha256 or size",
                              {{"component", comp.name}, {"platform", platform}});
          if (!f.contains("system_paths") || f.at("system_paths").empty() || !f.contains("library"))
            throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a system manifest row names its library and system_paths",
                              {{"component", comp.name}, {"platform", platform}});
        } else {
          file.sha256 = f.at("sha256").get<std::string>();
          file.size = f.at("size").get<uint64_t>();
        }
        file.disk_size = f.value("disk_size", uint64_t{0});
        file.files = strings(f, "files");
        file.strip = text(f, "strip");
        file.format = f.value("format", std::string("zip"));
        if (file.format != "zip" && file.format != "file")
          throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a manifest file format is neither zip nor file",
                            {{"format", file.format}});
        file.system_paths = strings(f, "system_paths");
        file.library = text(f, "library");
        file.version_file = text(f, "version_file");
        file.untested = f.value("untested", false);
        file.preload = strings(f, "preload");
        file.serves = strings(f, "serves");
        if (f.contains("gpu_sm"))
          for (const auto &[sm, g] : f.at("gpu_sm").items()) {
            if (sm.size() < 4 || sm.rfind("sm", 0) != 0 || sm.find_first_not_of("0123456789", 2) != std::string::npos)
              throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a manifest gpu_sm key is not sm<digits>", {{"gpu_sm", sm}});
            ComponentFile::GpuFiles gf;
            gf.files = strings(g, "files");
            gf.disk_size = g.value("disk_size", uint64_t{0});
            file.gpu_sm.emplace(sm, std::move(gf));
          }
        file.arch = text(f, "arch");
        file.glibc_min = text(f, "glibc_min");
        file.macos_min = text(f, "macos_min");
        if (!file.system() && file.sha256.size() != 64)
          throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a manifest sha256 is not 64 hex digits");
        comp.platforms.emplace(platform, std::move(file));
      }
      m.components.push_back(std::move(comp));
    }
  } catch (const EngineError &) {
    throw;
  } catch (const std::exception &e) {
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "the engine manifest is malformed", {{"error", e.what()}});
  }
  for (const auto &[engine, why] : m.unpacked) {
    if (m.pack_of_engine(engine))
      throw EngineError(DEPZ_E_INVALID_ARGUMENT, "an engine of native_unpacked is served by a pack",
                        {{"engine", engine}, {"pack", m.pack_of_engine(engine)->name}});
    // '{packs:<engine>}' names an engine some pack serves
    for (size_t at = why.find(kPacksOpen); at != std::string::npos; at = why.find(kPacksOpen, at + 1)) {
      const size_t end = why.find('}', at);
      const size_t from = at + std::char_traits<char>::length(kPacksOpen);
      if (end == std::string::npos || m.packs_of_engine(why.substr(from, end - from)).empty())
        throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a native_unpacked reason names the packs of an engine no pack serves",
                          {{"engine", engine}, {"reason", why}});
    }
  }
  // An engine not offered on a platform where a pack serving it has every file would hide a pack
  // that does exist there.
  for (const auto &[engine, row] : m.platform_unoffered)
    for (const auto &platform : row.platforms)
      for (const Pack *p : m.packs_of_engine(engine)) {
        bool all = !p->components.empty();
        for (const auto &cn : p->components)
          if (const Component *c = m.component(cn); c == nullptr || c->for_platform(platform) == nullptr) all = false;
        if (all)
          throw EngineError(DEPZ_E_INVALID_ARGUMENT,
                            "an engine of engine_platform_unoffered is served by a pack on that platform",
                            {{"engine", engine}, {"platform", platform}, {"pack", p->name}});
      }
  for (const auto &p : m.packs)
    for (const auto &c : p.components)
      if (!m.component(c))
        throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a pack names a component the manifest has not",
                          {{"pack", p.name}, {"component", c}});
  return m;
}

const Manifest &Manifest::builtin() {
  static const Manifest *m = new Manifest(parse(kBuiltinManifest));
  return *m;
}

std::string host_platform() {
#if defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64))
  return "windows-amd64";
#elif defined(_WIN32) && (defined(__aarch64__) || defined(_M_ARM64))
  return "windows-arm64";
#elif defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
  return "ios-arm64";
#elif defined(__APPLE__) && defined(__aarch64__)
  return "macos-arm64";
#elif defined(__APPLE__) && defined(__x86_64__)
  return "macos-x86_64";
#elif defined(__ANDROID__) && defined(__aarch64__)
  return "android-arm64";
#elif defined(__ANDROID__) && defined(__arm__)
  return "android-armv7";
#elif defined(__ANDROID__) && defined(__x86_64__)
  return "android-x86_64";  // the emulator's ABI (and Chromebooks')
#elif defined(__x86_64__)
  return "linux-x86_64";
#elif defined(__aarch64__)
  return "linux-aarch64";
#elif defined(__arm__)
  return "linux-armv7l";
#else
  return "unknown";
#endif
}

int compare_versions(const std::string &a, const std::string &b) {
  auto parts = [](const std::string &s) {
    std::vector<long> v;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, '.')) {
      long n = 0;
      for (char ch : item) {
        if (ch < '0' || ch > '9') break;
        n = n * 10 + (ch - '0');
      }
      v.push_back(n);
    }
    return v;
  };
  auto x = parts(a), y = parts(b);
  const size_t n = std::max(x.size(), y.size());
  x.resize(n, 0);
  y.resize(n, 0);
  for (size_t i = 0; i < n; i++)
    if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
  return 0;
}

std::string running_glibc_version() {
#ifdef DEPZ_HAVE_GLIBC_VERSION
  return gnu_get_libc_version();
#else
  return "";
#endif
}

std::string host_refusal(const ComponentFile &f, const std::string &host, const std::string &glibc) {
  if (f.platform != host) return "the component is for " + f.platform + ", this host is " + host;
  if (!f.glibc_min.empty()) {
    if (glibc.empty()) return "the component needs glibc " + f.glibc_min + "; this host has no glibc";
    if (compare_versions(glibc, f.glibc_min) < 0)
      return "the component needs glibc " + f.glibc_min + " or newer; this host has glibc " + glibc;
  }
  return "";
}

}  // namespace depz::engines
