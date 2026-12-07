// SPDX-License-Identifier: Apache-2.0
//
// The VC++ runtime companions rule (engines/vc_companions.hpp), on every system: the bundled
// companions (msvcp140_1.dll for onnxruntime, ...) are loaded only when the process has no
// msvcp140 yet or one at least the bundled version (a pure fill-in); beside an older one nothing
// is preloaded, and a runtime that needs a companion the process lacks is refused before its load
// with the companions and msvcp140's version named (for the preload files: their import and
// delay-import tables, read through the PE headers); beside one older than 14.40
// the loader's 1114 / 126 message speaks instead.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "engines/vc_companions.hpp"

using depz::engines::CompanionAction;
using depz::engines::companion_action;
using depz::engines::companion_refusal;
using depz::engines::VcVersion;

namespace {
const VcVersion bundle{14, 44, 35211, 0};
const VcVersion unknown{0, 0, 0, 0};
}  // namespace

TEST_CASE("the rule: preload only into nothing or into a core at least the bundled version") {
  // nothing loaded yet: the bundled set, as today
  CHECK(companion_action(true, bundle, false, unknown) == CompanionAction::load_bundled);
  // our bundled msvcp140 (the same version), or a newer system one: the bundle fills in
  CHECK(companion_action(true, bundle, true, bundle) == CompanionAction::load_bundled);
  CHECK(companion_action(true, bundle, true, VcVersion{14, 50, 35700, 0}) == CompanionAction::load_bundled);
  // a 14.40+ core older than the bundle (Temurin 25's 14.40), or one of unknown version: no preload
  CHECK(companion_action(true, bundle, true, VcVersion{14, 40, 33810, 0}) == CompanionAction::no_preload);
  CHECK(companion_action(true, bundle, true, VcVersion{14, 44, 35112, 0}) == CompanionAction::no_preload);
  CHECK(companion_action(true, bundle, true, unknown) == CompanionAction::no_preload);
  CHECK(companion_action(true, unknown, true, VcVersion{14, 50, 0, 0}) == CompanionAction::no_preload);
  // a core older than 14.40 (Oracle JDK 22's 14.36): no preload, the 1114 / 126 message speaks
  CHECK(companion_action(true, bundle, true, VcVersion{14, 36, 32532, 0}) == CompanionAction::leave_old);
  CHECK(companion_action(true, bundle, true, VcVersion{12, 0, 0, 0}) == CompanionAction::leave_old);
  // no bundle beside the SDK's DLLs (a build folder): nothing to preload
  CHECK(companion_action(false, unknown, false, unknown) == CompanionAction::none_bundled);
  CHECK(companion_action(false, unknown, true, VcVersion{14, 36, 0, 0}) == CompanionAction::none_bundled);
}

TEST_CASE("an older core lacking a companion a runtime needs: refused before the load, named") {
  const VcVersion temurin{14, 40, 33810, 0};
  auto r = companion_refusal(CompanionAction::no_preload, {"msvcp140_1.dll"}, temurin, false);
  CHECK(r.refused);
  CHECK(r.reason.find("lacks msvcp140_1.dll") != std::string::npos);
  CHECK(r.reason.find("(msvcp140.dll 14.40.33810.0)") != std::string::npos);
  CHECK(r.reason.size() <= 255);  // the C error's message holds 255 bytes: the link must not be cut
  CHECK(r.reason.find("https://aka.ms/vs/17/release/vc_redist.x64.exe") != std::string::npos);
  CHECK(r.details["vc_runtime_missing"] == nlohmann::json::array({"msvcp140_1.dll"}));
  CHECK(r.details["msvcp140_version"] == "14.40.33810.0");
  r = companion_refusal(CompanionAction::no_preload, {"msvcp140_1.dll", "msvcp140_2.dll"}, unknown, true);
  CHECK(r.refused);
  CHECK(r.reason.find("vc_redist.arm64.exe") != std::string::npos);
  CHECK(r.details["vc_runtime_missing"].size() == 2);
  CHECK_FALSE(r.details.contains("msvcp140_version"));
  // every companion missing: still within the 255 bytes, the link whole, all of them in details
  const std::vector<std::string> all = {"msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
                                        "msvcp140_codecvt_ids.dll", "vcruntime140_threads.dll"};
  r = companion_refusal(CompanionAction::no_preload, all, VcVersion{14, 40, 33810, 0}, true);
  CHECK(r.reason.size() <= 255);
  CHECK(r.reason.find("msvcp140_1.dll and 4 more") != std::string::npos);
  CHECK(r.reason.substr(r.reason.size() - 4) == ".exe");
  CHECK(r.details["vc_runtime_missing"].size() == 5);
  // a build folder without the bundle: the same refusal
  CHECK(companion_refusal(CompanionAction::none_bundled, {"msvcp140_1.dll"}, temurin, false).refused);
  // nothing missing; the bundle filled in; an old core (its own message): no refusal
  CHECK_FALSE(companion_refusal(CompanionAction::no_preload, {}, temurin, false).refused);
  CHECK_FALSE(companion_refusal(CompanionAction::load_bundled, {"msvcp140_1.dll"}, bundle, false).refused);
  CHECK_FALSE(companion_refusal(CompanionAction::leave_old, {"msvcp140_1.dll"}, VcVersion{14, 36, 32532, 0}, false).refused);
}

namespace {
// A minimal PE (one section at RVA 0x1000, file offset 0x200): its import descriptors name
// `imports`, its delay-import descriptors `delayed` (VC6 layout, virtual addresses, when
// `vc6_delay`), and `decoys` are the same kind of strings in its data, named by nothing.
std::string synthetic_pe(bool pe32_plus, const std::vector<std::string> &imports, const std::vector<std::string> &delayed,
                         const std::vector<std::string> &decoys, bool vc6_delay = false) {
  std::string f(0x200 + 0x1000, '\0');
  auto put16 = [&f](size_t at, uint32_t v) {
    f[at] = char(v & 0xff);
    f[at + 1] = char((v >> 8) & 0xff);
  };
  auto put32 = [&](size_t at, uint32_t v) {
    put16(at, v & 0xffff);
    put16(at + 2, v >> 16);
  };
  const uint64_t image_base = pe32_plus ? 0x180000000ull : 0x10000000ull;
  f[0] = 'M';
  f[1] = 'Z';
  put32(0x3C, 0x40);
  f.replace(0x40, 4, std::string("PE\0\0", 4));
  const uint32_t opt_size = pe32_plus ? 112 + 16 * 8 : 96 + 16 * 8;
  put16(0x44, pe32_plus ? 0x8664 : 0x14c);
  put16(0x46, 1);  // one section
  put16(0x54, opt_size);
  const size_t opt = 0x58;
  put16(opt, pe32_plus ? 0x20b : 0x10b);
  if (pe32_plus) {
    put32(opt + 24, uint32_t(image_base));
    put32(opt + 28, uint32_t(image_base >> 32));
  } else {
    put32(opt + 28, uint32_t(image_base));
  }
  put32(opt + (pe32_plus ? 108 : 92), 16);
  const size_t dirs = opt + (pe32_plus ? 112 : 96);
  const size_t sec = opt + opt_size;
  put32(sec + 8, 0x1000);   // VirtualSize
  put32(sec + 12, 0x1000);  // VirtualAddress
  put32(sec + 16, 0x1000);  // SizeOfRawData
  put32(sec + 20, 0x200);   // PointerToRawData
  auto file_at = [](uint32_t rva) { return size_t(rva - 0x1000 + 0x200); };
  uint32_t names = 0x1800;
  auto name = [&](const std::string &n) {
    const uint32_t at = names;
    f.replace(file_at(at), n.size(), n);
    names += uint32_t(n.size()) + 1;
    return at;
  };
  if (!imports.empty()) {
    put32(dirs + 8, 0x1000);
    put32(dirs + 12, uint32_t(20 * (imports.size() + 1)));
    for (size_t i = 0; i < imports.size(); ++i) {
      put32(file_at(0x1000 + uint32_t(20 * i)), 0x1700);  // a thunk list (empty)
      put32(file_at(0x1000 + uint32_t(20 * i) + 12), name(imports[i]));
      put32(file_at(0x1000 + uint32_t(20 * i) + 16), 0x1700);
    }
  }
  if (!delayed.empty()) {
    put32(dirs + 13 * 8, 0x1400);
    put32(dirs + 13 * 8 + 4, uint32_t(32 * (delayed.size() + 1)));
    for (size_t i = 0; i < delayed.size(); ++i) {
      const uint32_t at = name(delayed[i]);
      put32(file_at(0x1400 + uint32_t(32 * i)), vc6_delay ? 0 : 1);
      put32(file_at(0x1400 + uint32_t(32 * i) + 4), vc6_delay ? uint32_t(image_base + at) : at);
    }
  }
  uint32_t decoy_at = 0x1e00;
  for (const auto &d : decoys) {
    f.replace(file_at(decoy_at), d.size(), d);
    decoy_at += uint32_t(d.size()) + 1;
  }
  return f;
}

std::vector<std::string> imported(const std::string &bytes) {
  std::istringstream in(bytes);
  return depz::engines::pe_imported_dlls(in);
}
}  // namespace

TEST_CASE("a runtime's imported DLLs: the import and delay-import tables, never strings elsewhere") {
  using depz::engines::companions_imported;
  // onnxruntime.dll's shape: msvcp140_1.dll in the import table; the same names elsewhere in data
  // (an error string, a manifest) are not imports
  const auto ort = synthetic_pe(true, {"KERNEL32.dll", "MSVCP140.dll", "MSVCP140_1.dll", "VCRUNTIME140.dll"}, {},
                                {"msvcp140_2.dll", "vcruntime140_threads.dll"});
  CHECK(imported(ort) == std::vector<std::string>{"kernel32.dll", "msvcp140.dll", "msvcp140_1.dll", "vcruntime140.dll"});
  CHECK(companions_imported(imported(ort)) == std::vector<std::string>{"msvcp140_1.dll"});
  // only a decoy: nothing needed (the whole-file scan used to name it)
  const auto decoy_only = synthetic_pe(true, {"KERNEL32.dll", "MSVCP140.dll"}, {}, {"MSVCP140_1.dll"});
  CHECK(companions_imported(imported(decoy_only)).empty());
  // a delay-loaded companion counts (RVA layout and the VC6 layout's virtual addresses), PE32 too
  const auto delayed = synthetic_pe(true, {"KERNEL32.dll"}, {"msvcp140_atomic_wait.dll"}, {"msvcp140_1.dll"});
  CHECK(companions_imported(imported(delayed)) == std::vector<std::string>{"msvcp140_atomic_wait.dll"});
  const auto vc6 = synthetic_pe(false, {"KERNEL32.dll"}, {"MSVCP140_2.dll"}, {}, true);  // 32-bit VAs: PE32 only
  CHECK(companions_imported(imported(vc6)) == std::vector<std::string>{"msvcp140_2.dll"});
  const auto pe32 = synthetic_pe(false, {"MSVCP140_1.dll"}, {"VCRUNTIME140_THREADS.dll"}, {"msvcp140_2.dll"});
  CHECK(companions_imported(imported(pe32)) == std::vector<std::string>{"msvcp140_1.dll", "vcruntime140_threads.dll"});
  // a longer name is not a companion
  CHECK(companions_imported(imported(synthetic_pe(true, {"msvcp140_1.dllx"}, {}, {}))).empty());
  // not a PE, a truncated one, an empty stream: nothing, no crash
  CHECK(imported("MZ...MSVCP140_1.dll").empty());
  CHECK(imported(ort.substr(0, 0x100)).empty());
  CHECK(imported(std::string()).empty());
  std::string bad_pe = ort;
  bad_pe.replace(0x3C, 4, std::string("\xF0\xFF\xFF\x7F", 4));  // e_lfanew far past the end
  CHECK(imported(bad_pe).empty());
}

TEST_CASE("the list is make_dist.py's VC_ENGINE_RUNTIME") {
  const std::string want[] = {"msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll", "msvcp140_codecvt_ids.dll",
                              "vcruntime140_threads.dll"};
  size_t i = 0;
  for (const char *c : depz::engines::kVcCompanions) CHECK(std::string(c) == want[i++]);
  CHECK(i == 5);
}

TEST_CASE("on this system: callable twice; a runtime file with no companion is never refused") {
  depz::engines::load_vc_runtime_companions();
  depz::engines::load_vc_runtime_companions();
  CHECK_FALSE(depz::engines::runtime_companion_refusal("/nowhere/onnxruntime.dll").refused);
}
