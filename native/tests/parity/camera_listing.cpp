// SPDX-License-Identifier: Apache-2.0
//
// The camera-listing family (contracts/cameras/listing.json): the attached DEPZ
// cameras each system lists from its raw facts, found without opening a device
// (platform/camera_listing.hpp; Python: PlatformBackend.list_cameras and
// system_info's AttachedCamera). Every system's cases run on any host: the
// facts are the vector's. Linux's go through a sysfs tree built from them and
// linux_enum's reader (Linux hosts; elsewhere skipped: there is no sysfs reader).
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <system_error>

#include <depz/depz.h>

#include "cameras/camera_models.hpp"
#include "cameras/camera_specs.hpp"
#include "parity.hpp"
#include "platform/camera_listing.hpp"

#if defined(__linux__)
#include <unistd.h>
#endif

namespace depz::parity {

namespace {

namespace fs = std::filesystem;
using platform::ListedCamera;

std::optional<std::string> opt(const json &j, const char *key) {
  const json &v = j.at(key);
  return v.is_null() ? std::nullopt : std::optional<std::string>(v.get<std::string>());
}

platform::NamedCaptureFacts named_facts(const json &f) {
  platform::NamedCaptureFacts out;
  for (const json &c : f.at("captures")) out.captures.push_back({c.at("name").get<std::string>(), c.at("index").get<int>()});
  for (const json &d : f.at("usb_devices"))
    out.usb_devices.push_back({opt(d, "name"), opt(d, "usb_serial"), opt(d, "vid"), opt(d, "pid"), std::nullopt});
  return out;
}

#if defined(__linux__)
void put(const fs::path &p, const json &text) {
  if (text.is_null()) return;
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text.get<std::string>() << "\n";
}

// The tree tools/camera_listing/make_listing_vectors.py builds (build_sysfs).
std::vector<ListedCamera> list_linux_case(const json &facts, const fs::path &root) {
  const fs::path v4l = root / "class" / "video4linux";
  platform::LinuxFacts lf;
  std::map<std::string, std::optional<bool>> access;
  for (const json &n : facts.at("nodes")) {
    const std::string node = n.at("node");
    const fs::path dir = v4l / node;
    fs::create_directories(dir);
    put(dir / "index", n.at("index"));
    fs::path dev;
    const json &usb = n.at("usb");
    if (usb.is_null()) {
      dev = root / "devices" / "pci" / node;
      put(dev / "name", "not on a USB bus");
    } else {
      const fs::path parent = root / "devices" / "usb" / node;
      dev = parent / "1-1:1.0";
      fs::create_directories(dev);
      put(parent / "idVendor", usb.at("vid"));
      put(parent / "idProduct", usb.at("pid"));
      put(parent / "product", usb.at("product"));
      put(parent / "serial", usb.at("usb_serial"));
      put(dev / "interface", usb.at("interface"));
    }
    fs::create_directory_symlink(dev, dir / "device");
    const json &a = n.at("accessible");
    access["/dev/" + node] = a.is_null() ? std::nullopt : std::optional<bool>(a.get<bool>());
  }
  lf.devices = platform::list_usb_video_devices(root.string());
  for (const auto &d : lf.devices) lf.accessible.push_back(access.count(d.os_id) ? access[d.os_id] : std::optional<bool>(false));
  return platform::list_linux(lf);
}
#endif

json listed_json(const ListedCamera &c) {
  auto o = [](const std::optional<std::string> &t) { return t ? json(*t) : json(nullptr); };
  return {{"os_id", c.os_id},   {"device", c.device},         {"name", c.name},
          {"serial", c.serial}, {"label", c.label},           {"usb_serial", o(c.usb_serial)},
          {"vid", o(c.vid)},    {"pid", o(c.pid)},
          {"accessible", c.accessible ? json(*c.accessible) : json(nullptr)}};
}

}  // namespace

Result run_camera_listing(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "cameras" / "listing.json");
  size_t k = 0;
  for (const json &c : doc.at("cases")) {
    const std::string system = c.at("system");
    const std::string what = c.at("what");
    std::vector<ListedCamera> got;
    if (system == "linux") {
#if defined(__linux__)
      const fs::path root = fs::temp_directory_path() /
                            ("depz-parity-listing-" + std::to_string(::getpid()) + "-" + std::to_string(k++));
      got = list_linux_case(c.at("facts"), root);
      if (c.contains("on_port")) {
        // the capture device on each port, any name (camera_on_usb_port's lookup): the
        // platform's reader over the same tree
        Check pc(r, "camera-listing on_port " + what);
        for (const json &want : c.at("on_port")) {
          const std::string port = want.at("usb_port");
          const std::optional<platform::UsbVideoDevice> d = platform::usb_video_device_on_port(port, root.string());
          const json g = d ? json{{"os_id", d->os_id}, {"name", d->interface.value_or(d->product.value_or(""))}}
                           : json(nullptr);
          if (g != want.at("found")) pc.fail(port + ": " + g.dump() + " != " + want.at("found").dump());
        }
      }
      std::error_code ec;
      fs::remove_all(root, ec);
#else
      r.skipped++;
      r.skipped_why = "the Linux cases read a sysfs tree: Linux hosts only";
      continue;
#endif
    } else if (system == "windows") {
      got = platform::list_windows(named_facts(c.at("facts")));
    } else {
      got = platform::list_macos(named_facts(c.at("facts")));
    }
    Check ch(r, "camera-listing " + what);
    const json &want = c.at("listed");
    if (!ch.equal("count", got.size(), want.size())) continue;
    for (size_t i = 0; i < got.size(); i++) {
      const json g = listed_json(got[i]);
      for (const auto &[key, value] : want[i].items())
        if (g.at(key) != value) ch.fail("[" + std::to_string(i) + "]." + key + ": " + g.at(key).dump() + " != " + value.dump());
    }
  }
  (void)k;
  return r;
}

}  // namespace depz::parity

namespace depz::parity {

// The camera-family-modes family (contracts/cameras/family_modes.json): each family's
// offered modes through the C ABI (depz_camera_family_modes_count / _at), field by field with
// their geometry; the removed modes and some slugs through depz_camera_family_mode
// (CameraSpec.get_mode): the mode, or the reference's refusal: its code and its details byte for byte.
namespace {

using ojson = nlohmann::ordered_json;

ojson mode_json(const depz_mode_t &m) {
  return {{"slug", m.slug},         {"width", m.width},     {"height", m.height}, {"eye_width", m.eye_width},
          {"eye_height", m.eye_height}, {"fps", m.fps},     {"fourcc", m.fourcc}, {"stereo", m.stereo != 0},
          {"is_default", m.is_default != 0}, {"scale_x", m.scale_x}, {"scale_y", m.scale_y},
          {"crop_x", m.crop_x},     {"crop_y", m.crop_y},   {"eye", m.eye},       {"kind", m.kind}};
}

void same_mode(Check &c, const depz_mode_t &m, const ojson &w) {
  const ojson got = mode_json(m);
  for (const auto &[key, value] : w.items()) {
    if (key == "refused" || key == "message" || key == "details") continue;  // the lookup's own fields
    if (!got.contains(key)) {
      c.fail(std::string(m.slug) + "." + key + ": a field of the vectors this harness does not know");
      continue;
    }
    if (got.at(key) != value) c.fail(std::string(m.slug) + "." + key + ": " + got.at(key).dump() + " != " + value.dump());
  }
}

std::string last_details() {
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string buf(needed, '\0');
  depz_last_error_details(buf.data(), buf.size(), &needed);
  return buf.c_str();
}

// depz_camera_family_mode against one get_mode record ({"mode": ...} or {"refused", "message", "details"}; the message is not compared).
void check_lookup(Check &c, const std::string &family, const std::string &slug, const ojson &w) {
  depz_mode_t m{};
  m.struct_size = sizeof m;
  const depz_status st = depz_camera_family_mode(family.c_str(), slug.c_str(), &m);
  const std::string name = depz_status_name(st);
  if (!w.contains("refused")) {
    if (c.equal(slug + " status", name, std::string("ok"))) same_mode(c, m, w.at("mode"));
    return;
  }
  if (!c.equal(slug + " status", name, w.at("refused").get<std::string>())) return;
  // the code and the details are the contract; the message is a log line and may differ
  // (it is not compared: depz_error_t.message also holds only 255 bytes)
  if (!w.contains("details")) return;
  // the details as the reference's dict, in its order, written compactly: byte for byte
  const std::string want = w.at("details").dump();
  c.equal(slug + " details", last_details(), want);
  // a removed mode's record carries the mode: *out is filled with it all the same; a slug
  // that matches nothing ("lookups", not_found) leaves *out as it was
  if (w.contains("width")) same_mode(c, m, w);
}

}  // namespace

Result run_camera_family_modes(const std::filesystem::path &contracts) {
  Result r;
  const ojson doc = ojson::parse(std::ifstream(contracts / "cameras" / "family_modes.json"));
  for (const auto &[family, modes] : doc.at("families").items()) {
    Check c(r, "camera-family-modes " + family);
    size_t n = 99;
    if (!c.equal("status", std::string(depz_status_name(depz_camera_family_modes_count(family.c_str(), &n))),
                 std::string("ok")))
      continue;
    if (!c.equal("count", n, modes.size())) continue;
    for (size_t i = 0; i < n; i++) {
      depz_mode_t m{};
      m.struct_size = sizeof m;
      if (!c.truth("mode_at " + std::to_string(i), depz_camera_family_mode_at(family.c_str(), i, &m) == DEPZ_OK)) break;
      same_mode(c, m, modes[i]);
    }
    depz_mode_t past{};
    past.struct_size = sizeof past;
    c.truth("past the end is invalid_argument",
            depz_camera_family_mode_at(family.c_str(), n, &past) == DEPZ_E_INVALID_ARGUMENT);
  }
  for (const auto &[family, removed] : doc.at("removed").items()) {
    Check c(r, "camera-family-modes " + family + " removed");
    for (const auto &w : removed) check_lookup(c, family, w.at("slug").get<std::string>(), w);
  }
  const ojson &fast = doc.at("fast_modes");
  for (const auto &[family, w] : fast.at("families").items()) {
    Check c(r, "camera-family-modes " + family + " fast");
    const cameras::FamilyData *f = cameras::spec_by_camera_family(family);
    const auto same = [&](const cameras::ModeData *rows, size_t n, const ojson &want) {
      if (!c.equal("count", n, want.size())) return;
      for (size_t i = 0; i < n; i++) {
        c.equal("slug", std::string(rows[i].slug), want[i].at("slug").get<std::string>());
        c.equal("kind", std::string(rows[i].kind), want[i].at("kind").get<std::string>());
        c.truth("rate and scale", rows[i].fps == want[i].at("fps").get<double>() &&
                                      rows[i].scale_x == want[i].at("scale_x").get<double>());
      }
    };
    ojson all = w.at("modes");  // those held back come last
    for (const auto &m : w.at("held_back")) all.push_back(m);
    same(f->modes + f->n_modes, f->n_fast_modes, all);
    c.equal("held back", f->n_held_back, w.at("held_back").size());
    same(f->removed + f->n_removed, f->n_fast_removed, w.at("removed"));
  }
  {
    Check c(r, "camera-family-modes fast rule");
    for (const auto &w : fast.at("rule")) {
      const cameras::CameraModel *model =
          cameras::camera_model_of_serial(w.at("serial_prefix").get<std::string>() + "00000000");
      if (!c.truth("model", model != nullptr)) continue;
      cameras::FamilyData f = *cameras::spec_by_camera_family(model->camera_family);
      (model->eye_rotations_deg[0] != 0 ? f.fast_modes_firmware_turned_eyes : f.fast_modes_firmware) =
          w.at("from_firmware").is_null() ? 0 : w.at("from_firmware").get<int64_t>();
      const std::optional<int64_t> firmware =
          w.at("firmware").is_null() ? std::nullopt : std::optional<int64_t>(w.at("firmware").get<int64_t>());
      const bool has = cameras::has_fast_modes(f, *model, firmware);
      c.equal(w.dump().substr(0, 80), has, w.at("has").get<bool>());
      if (has) f = cameras::with_fast_modes(f, model->eye_rotations_deg[0] != 0 || model->eye_rotations_deg[1] != 0);
      ojson offered = ojson::array();
      for (size_t i = 0; i < f.n_modes; i++) offered.push_back(f.modes[i].slug);
      c.equal("offered", offered.dump(), w.at("offered").dump());
    }
  }
  const ojson &added = doc.at("added_modes");
  for (const auto &[family, w] : added.at("families").items()) {
    Check c(r, "camera-family-modes " + family + " added");
    const cameras::FamilyData &f = cameras::with_added_modes(*cameras::spec_by_camera_family(family));
    for (const auto &m : w.at("modes")) {
      const cameras::ModeData *got = cameras::find_mode(cameras::with_fast_modes(f), m.at("slug").get<std::string>());
      if (!c.truth("mode", got != nullptr)) continue;
      c.truth("rate, scale and kind", got->fps == m.at("fps").get<double>() &&
                                          got->scale_x == m.at("scale_x").get<double>() &&
                                          m.at("kind").get<std::string>() == got->kind);
    }
    for (const auto &m : w.at("held_back")) {  // no camera's, a recording's
      const std::string slug = m.at("slug").get<std::string>();
      c.truth("held back", cameras::find_mode(cameras::with_fast_modes(f), slug) == nullptr);
      const cameras::ModeData *got = cameras::find_mode(cameras::with_known_modes(f), slug);
      c.truth("held back, of a recording", got != nullptr && got->scale_x == m.at("scale_x").get<double>());
    }
    for (const auto &m : w.at("removed"))
      c.truth("removed", cameras::removed_mode(cameras::with_fast_modes(f), m.at("slug").get<std::string>()) != nullptr);
  }
  {
    Check c(r, "camera-family-modes added rule");
    for (const auto &w : added.at("rule")) {
      const cameras::CameraModel *model =
          cameras::camera_model_of_serial(w.at("serial_prefix").get<std::string>() + "00000000");
      if (!c.truth("model", model != nullptr)) continue;
      cameras::FamilyData f = *cameras::spec_by_camera_family(model->camera_family);
      const bool turned = model->eye_rotations_deg[0] != 0 || model->eye_rotations_deg[1] != 0;
      (turned ? f.added_modes_firmware_turned_eyes : f.added_modes_firmware) =
          w.at("from_firmware").is_null() ? 0 : w.at("from_firmware").get<int64_t>();
      const std::optional<int64_t> firmware =
          w.at("firmware").is_null() ? std::nullopt : std::optional<int64_t>(w.at("firmware").get<int64_t>());
      const bool has = cameras::has_added_modes(f, *model, firmware);
      c.equal(w.dump().substr(0, 80), has, w.at("has").get<bool>());
      if (!has) continue;
      const cameras::FamilyData with = cameras::with_fast_modes(cameras::with_added_modes(f), turned);
      ojson offered = ojson::array();
      for (size_t i = 0; i < with.n_modes; i++) offered.push_back(with.modes[i].slug);
      c.equal("offered", offered.dump(), w.at("offered").dump());
      for (const auto &held : w.at("held_back")) {
        const cameras::ModeData *m = cameras::removed_mode(with, held.get<std::string>());
        const auto refusal = m != nullptr ? cameras::check_offered(with, *m) : std::nullopt;
        c.truth("held back: refused", refusal.has_value() && refusal->message.find(with.held_back_why) != std::string::npos);
      }
    }
  }
  {
    Check c(r, "camera-family-modes lookups");
    for (const auto &w : doc.at("lookups"))
      check_lookup(c, w.at("camera_family").get<std::string>(), w.at("slug").get<std::string>(), w);
    depz_mode_t m{};
    m.struct_size = sizeof m;
    c.truth("null family", depz_camera_family_mode(nullptr, "x", &m) == DEPZ_E_INVALID_ARGUMENT);
    c.truth("null slug", depz_camera_family_mode("varius", nullptr, &m) == DEPZ_E_INVALID_ARGUMENT);
    c.truth("null out", depz_camera_family_mode("varius", "x", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  }
  return r;
}

}  // namespace depz::parity

namespace depz::parity {

namespace {

// A number of the C struct as the reference's JSON has it: null for NaN (not bounded).
json number_or_null(double v) { return std::isnan(v) ? json(nullptr) : json(v); }

// The vector's value (a number, a word, null) against the C struct's.
bool same_value(const json &want, bool has, double number, const char *text, bool is_text) {
  if (want.is_null()) return !has;
  if (!has) return false;
  if (is_text) return want.is_string() && want.get<std::string>() == text;
  if (want.is_boolean()) return number == (want.get<bool>() ? 1.0 : 0.0);
  return want.is_number() && want.get<double>() == number;
}

}  // namespace

// The camera-family-controls family (contracts/cameras/family_controls.json): each family's
// controls on this system ("win32", "linux", "darwin") through the C ABI
// (depz_camera_family_controls_count / _at / _enum_member), every field of the reference's
// Control.to_dict.
Result run_camera_family_controls(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "cameras" / "family_controls.json");
#if defined(_WIN32)
  const char *host = "win32";
#elif defined(__APPLE__) || defined(__ANDROID__)
  const char *host = "darwin";  // (Android's too: the V4L2 table, no automatic exposure of the SDK's)
#else
  const char *host = "linux";
#endif
  static const char *const kTypes[] = {"", "int", "float", "bool", "enum"};
  for (const auto &[family, all] : doc.at("hosts").at(host).items()) {
    Check c(r, "camera-family-controls " + family);
    json rows = json::array();
    for (const json &row : all) {
#if !defined(DEPZ_PARITY_CLOSED)
      // the settings of the SDK's automatic exposure: the closed part's
      static const std::set<std::string> kExposure{"exposure_ms", "exposure_min_ms", "exposure_max_ms",
                                                   "gain_min", "gain_max", "exposure_priority", "exposure_lock"};
      if (kExposure.count(row.at("name").get<std::string>()) != 0) continue;
#endif
      rows.push_back(row);
    }
    size_t n = 99;
    if (!c.equal("status", std::string(depz_status_name(depz_camera_family_controls_count(family.c_str(), &n))),
                 std::string("ok")))
      continue;
    if (!c.equal("count", n, rows.size())) continue;
    for (size_t i = 0; i < n; i++) {
      depz_control_t k{};
      k.struct_size = sizeof k;
      if (!c.truth("control_at " + std::to_string(i), depz_camera_family_control_at(family.c_str(), i, &k) == DEPZ_OK))
        break;
      const json &w = rows[i];
      const std::string at = w.at("name").get<std::string>() + ".";
      c.equal(at + "name", std::string(k.name), w.at("name").get<std::string>());
      c.equal(at + "label", std::string(k.label), w.at("label").get<std::string>());
      c.equal(at + "unit", std::string(k.unit), w.at("unit").get<std::string>());
      c.equal(at + "type", std::string(k.type >= 1 && k.type <= 4 ? kTypes[k.type] : "?"),
              w.at("type").get<std::string>());
      for (const auto &[key, got] : {std::pair<const char *, double>{"min", k.min}, {"max", k.max}, {"step", k.step}}) {
        const json g = number_or_null(got), &want = w.at(key);
        if (!(g.is_null() ? want.is_null() : (want.is_number() && want.get<double>() == got)))
          c.fail(at + key + ": " + g.dump() + " != " + want.dump());
      }
      c.truth(at + "value", same_value(w.at("value"), k.has_value != 0, k.value, k.value_text, k.is_text != 0));
      c.truth(at + "default",
              same_value(w.at("default"), k.has_default != 0, k.default_value, k.default_text, k.is_text != 0));
      c.equal(at + "writable", k.writable != 0, w.at("writable").get<bool>());
      c.equal(at + "auto_companion", std::string(k.auto_companion),
              w.at("auto_companion").is_null() ? std::string() : w.at("auto_companion").get<std::string>());
      c.equal(at + "updatable_by_auto", k.updatable_by_auto != 0, w.at("updatable_by_auto").get<bool>());
      const json &members = w.at("enum_values");
      if (!c.equal(at + "enum_count", static_cast<size_t>(k.enum_count), members.size())) continue;
      for (size_t m = 0; m < members.size(); m++) {
        depz_enum_member_t e{};
        e.struct_size = sizeof e;
        if (!c.truth(at + "enum_member " + std::to_string(m),
                     depz_camera_family_control_enum_member(family.c_str(), k.name, m, &e) == DEPZ_OK))
          break;
        c.truth(at + "enum value " + std::to_string(m), same_value(members[m][0], true, e.value, e.value_text,
                                                                     k.is_text != 0));
        c.equal(at + "enum label " + std::to_string(m), std::string(e.label), members[m][1].get<std::string>());
      }
    }
    depz_control_t past{};
    past.struct_size = sizeof past;
    c.truth("past the end is invalid_argument",
            depz_camera_family_control_at(family.c_str(), n, &past) == DEPZ_E_INVALID_ARGUMENT);
  }
  return r;
}

}  // namespace depz::parity
