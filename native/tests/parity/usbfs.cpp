// SPDX-License-Identifier: Apache-2.0
//
// The usbfs family (contracts/usbfs/vectors.json, README.md): the native usbfs backend's
// UVC layer (platform/uvc_usb) against the reference's - the descriptors, the strings and
// the listing made of them, the alternate-setting choice, probe and commit (the requests
// replayed by a stand-in endpoint 0), the payloads into frames, the errors of a USB call,
// the controls' requests. The flash read of the section flash_read is closed (the closed
// part's runner of this family). Linux and Android only: the backend and the errno numbers
// of the vectors are Linux's. The section app_devices (the set of cameras a program hands
// over, platform/app_devices) is logic alone: it runs on every system.
#include <cerrno>
#include <memory>
#include <string>

#include "parity.hpp"
#include "common/abi.hpp"
#include "platform/app_devices.hpp"

#if defined(__linux__)
#include "cameras/name_rule.hpp"
#include "platform/camera_controls.hpp"
#include "platform/uvc_usb.hpp"
#endif

namespace depz::parity {

namespace {

// app_devices: the reference's steps replayed on platform/app_devices with stand-in devices
// (a handle whose release says "closed", an alive flag the step "gone" clears).
void run_app_devices(const json &doc, Result &r) {
  using depz::platform::AppDevices;
  using depz::platform::ListedCamera;
  struct Stand {
    bool gone = false;
  };
  auto check = [&r](bool ok, const std::string &what) {
    if (ok) {
      r.passed++;
    } else {
      r.failed++;
      r.failures.push_back(what);
    }
  };
  const json &devices = doc.at("devices");
  const std::string vid = doc.at("vid"), pid = doc.at("pid");
  auto listed_of = [&](const std::string &device, const std::string &os_id) {
    const json &d = devices.at(device);
    auto text = [](const json &v) -> std::optional<std::string> {
      const std::string t = v.get<std::string>();
      return t.empty() ? std::nullopt : std::optional<std::string>(t);
    };
    return depz::platform::listed_usb_device(text(d.at("interface")), text(d.at("product")), text(d.at("usb_serial")),
                                             vid, pid, os_id, std::nullopt);
  };
  auto camera_json = [](const ListedCamera &c) {
    return json{{"name", c.name},
                {"serial", c.serial},
                {"device", c.device},
                {"accessible", c.accessible ? json(*c.accessible) : json(nullptr)},
                {"app_provided", c.app_provided}};
  };
  size_t dropped_total = 0;
  AppDevices set;
  AppDevices::Reader reader;
  const AppDevices::Log log = [&](depz_log_level level, const std::string &msg) {
    if (level == DEPZ_LOG_WARNING && msg.rfind("camera events: the queue is full", 0) == 0) dropped_total++;
  };
  std::map<std::string, std::vector<std::shared_ptr<Stand>>> stands;
  std::map<std::string, std::vector<std::weak_ptr<Stand>>> handles;
  auto add = [&](const std::string &device, const std::string &node) -> ListedCamera {
    auto stand = std::make_shared<Stand>();
    stands[node].push_back(stand);
    handles[node].push_back(stand);
    std::optional<ListedCamera> listed = listed_of(device, node);
    std::shared_ptr<Stand> hold = stand;
    stand.reset();
    if (!listed)  // device_from_camera's refusal of a USB device that is no DEPZ camera
      throw depz::detail::DepzError(DEPZ_E_UNRECOGNISED_CAMERA, "not a DEPZ camera", "{}");
    std::weak_ptr<Stand> look = hold;
    return set.add(std::move(*listed), std::move(hold), [look] {
      auto s = look.lock();
      return s && !s->gone;
    }, log);
  };
  for (const json &step : doc.at("steps")) {
    const std::string op = step.at("op");
    const std::string what = "app_devices " + step.dump();
    json got = json::object();
    try {
      if (op == "add") {
        got["result"] = camera_json(add(step.at("device"), step.at("node")));
      } else if (op == "remove") {
        got["result"] = set.remove(step.at("serial").get<std::string>(), log);
      } else if (op == "gone") {
        for (auto &w : handles[step.at("node")])
          if (auto s = w.lock()) s->gone = true;
      } else if (op == "churn") {
        const size_t before = set.dropped();
        for (int i = 0; i < step.at("n").get<int>(); i++) {
          add("A", "/dev/bus/usb/001/003");
          set.remove("RRX6L1PSJ4", log);
        }
        got["dropped"] = set.dropped() - before;
      } else if (op == "list") {
        std::vector<ListedCamera> system;
        for (const json &d : step.at("system")) system.push_back(*listed_of(d.at("device"), d.at("os_id")));
        json listing = json::array();
        for (const ListedCamera &c : depz::platform::merge_listing(std::move(system), set.listed(log)))
          listing.push_back(
              {{"name", c.name}, {"serial", c.serial}, {"device", c.os_id}, {"app_provided", c.app_provided}});
        got["listing"] = listing;
      }
    } catch (const depz::detail::DepzError &e) {
      got["error"] = depz_status_name(e.code());
    }
    // the stand-ins of this step are the set's alone now: closed when it let them go
    for (auto &[node, list] : stands) list.clear();
    json events = json::array();
    while (auto e = set.wait(reader, 0, log))
      events.push_back({{"kind", e->kind == DEPZ_CAMERA_EVENT_ATTACHED ? "attached" : "detached"}, {"serial", e->camera.serial}});
    got["events"] = events;
    if (op == "add") got["closed_after"] = handles[step.at("node")].back().expired();
    json want = json::object();
    for (const char *k : {"result", "error", "events", "closed_after", "listing", "dropped"})
      if (step.contains(k)) want[k] = step.at(k);
    check(got == want, what.substr(0, 160) + ": got " + got.dump().substr(0, 400));
  }
  check(set.dropped() == dropped_total, "app_devices: every dropped event is logged");
}

}  // namespace

#if defined(__linux__)

namespace {

namespace uvc = depz::platform::uvc;

std::string unhex(const std::string &h) {
  std::string out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

std::string hex(const std::string &b) {
  static const char *d = "0123456789abcdef";
  std::string out;
  for (unsigned char c : b) {
    out += d[c >> 4];
    out += d[c & 15];
  }
  return out;
}

int speed_of(const std::string &s) {
  if (s == "full") return uvc::SPEED_FULL;
  if (s == "high") return uvc::SPEED_HIGH;
  if (s == "super") return uvc::SPEED_SUPER;
  if (s == "super_plus") return uvc::SPEED_SUPER_PLUS;
  return uvc::SPEED_UNKNOWN;
}

std::string code_name(depz_status c) { return depz_status_name(c); }

// Endpoint 0 that replays a request log: each request must be the log's next control row;
// the row's answer is returned ("stall": EPIPE).
class Replay final : public uvc::Endpoint0 {
 public:
  explicit Replay(const json &rows) {
    for (const json &r : rows)
      if (r.at(0) == "control") rows_.push_back(r);
  }
  uvc::Bytes control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, const uvc::Bytes &out,
                     uint16_t in_length, uint32_t) override {
    json got = {"control", type, request, value, index};
    if (type & 0x80) got.push_back(in_length);
    else got.push_back(hex(out));
    if (at_ >= rows_.size()) {
      mismatch = "an extra request " + got.dump();
      throw uvc::UsbOsError(EPIPE, "extra");
    }
    const json &want = rows_[at_++];
    json head = json::array();
    for (size_t k = 0; k < 6; k++) head.push_back(want.at(k));
    if (head != got && mismatch.empty()) mismatch = "request " + std::to_string(at_ - 1) + ": " + got.dump() + " != " + head.dump();
    const std::string answer = want.at(6);
    if (answer == "stall") throw uvc::UsbOsError(EPIPE, "[Errno 32] Broken pipe");
    return unhex(answer);
  }
  bool done() const { return at_ == rows_.size(); }
  std::string mismatch;

 private:
  std::vector<json> rows_;
  size_t at_ = 0;
};

void check(Result &r, bool ok, const std::string &what) {
  if (ok) {
    r.passed++;
  } else {
    r.failed++;
    r.failures.push_back(what);
  }
}

json parsed_json(const uvc::UvcDescriptors &u) {
  json formats = json::array();
  for (const auto &f : u.formats) {
    json frames = json::array();
    for (const auto &fr : f.frames)
      frames.push_back({{"index", fr.index},
                        {"width", fr.width},
                        {"height", fr.height},
                        {"max_buffer", fr.max_buffer},
                        {"default_interval", fr.default_interval},
                        {"intervals", fr.intervals},
                        {"continuous", fr.continuous}});
    formats.push_back({{"index", f.index}, {"fourcc", f.fourcc}, {"compressed", f.compressed}, {"frames", frames}});
  }
  json alts = json::array();
  for (const auto &a : u.alts)
    alts.push_back({{"alt", a.alt},
                    {"endpoint", a.endpoint},
                    {"transfer", a.transfer},
                    {"max_packet", a.max_packet},
                    {"interval", a.interval},
                    {"bytes_per_interval",
                     {{"full", a.bytes_per_interval(uvc::SPEED_FULL)},
                      {"high", a.bytes_per_interval(uvc::SPEED_HIGH)},
                      {"super", a.bytes_per_interval(uvc::SPEED_SUPER)}}}});
  auto unit = [](const auto &x) { return x ? json{x->first, x->second} : json(nullptr); };
  json xus = json::array();
  for (const auto &[id, guid] : u.extension_units) xus.push_back({id, hex(guid)});
  return {{"vid", u.vid},
          {"pid", u.pid},
          {"bcd_device", u.bcd_device},
          {"bcd_uvc", u.bcd_uvc},
          {"strings",
           {{"manufacturer", u.i_manufacturer}, {"product", u.i_product}, {"serial", u.i_serial},
            {"video_control", u.vc_string}}},
          {"vc_interface", u.vc_interface},
          {"vs_interface", u.vs_interface},
          {"vs_endpoint", u.vs_endpoint},
          {"camera_terminal", unit(u.camera_terminal)},
          {"processing_unit", unit(u.processing_unit)},
          {"extension_units", xus},
          {"formats", formats},
          {"alts", alts}};
}

}  // namespace

Result run_usbfs(const std::filesystem::path &contracts) {
  const json doc = load(contracts / "usbfs" / "vectors.json");
  Result r;
  // camera: the descriptors
  const uvc::UvcDescriptors u = uvc::parse_descriptors(unhex(doc.at("camera").at("descriptors_hex")));
  {
    const json got = parsed_json(u), want = doc.at("camera").at("parsed");
    for (auto it = want.begin(); it != want.end(); ++it)
      check(r, got.contains(it.key()) && got.at(it.key()) == it.value(),
            "camera.parsed." + it.key() + ": " + (got.contains(it.key()) ? got.at(it.key()).dump().substr(0, 300) : "(none)"));
  }
  // strings: the requests and the listing made of them (the reference's device_from_camera)
  {
    const json &s = doc.at("strings");
    Replay ep0(s.at("requests"));
    const int langid = uvc::read_langid(ep0);
    const auto product = uvc::read_string(ep0, u.i_product, langid);
    const auto serial = uvc::read_string(ep0, u.i_serial, langid);
    const auto interface = uvc::read_string(ep0, u.vc_string, langid);
    check(r, ep0.mismatch.empty() && ep0.done(), "strings.requests: " + ep0.mismatch);
    const std::string label = interface ? *interface : product.value_or("");
    const json &dev = s.at("device");
    const auto ident = depz::cameras::camera_identity(u.vid, u.pid, interface, product, serial);
    check(r,
          ident.kind != "unknown" && ident.name == dev.at("label").get<std::string>() &&
              ident.display_name.value_or("") == dev.at("name").get<std::string>() &&
              ident.serial.value_or("") == dev.at("serial").get<std::string>() &&
              serial.value_or("") == dev.at("usb_serial").get<std::string>(),
          "strings.device: " + label);
  }
  // alt_choice
  for (const json &c : doc.at("alt_choice")) {
    uvc::UvcDescriptors d = u;
    if (c.contains("alts")) {
      d.alts.clear();
      for (const json &a : doc.at("alt_settings").at(c.at("alts").get<std::string>())) {
        uvc::AltSetting s{a.at("alt").get<int>(), 0x81, "iso", a.at("max_packet").get<int>(), 1, std::nullopt};
        if (!a.at("ss_bytes_per_interval").is_null()) s.ss_bytes_per_interval = a.at("ss_bytes_per_interval").get<int>();
        d.alts.push_back(s);
      }
    }
    std::string got;
    try {
      got = std::to_string(uvc::choose_alt(d, c.at("bandwidth").get<uint32_t>(), speed_of(c.at("speed"))).alt);
    } catch (const depz::detail::DepzError &e) {
      got = code_name(e.code());
    }
    const std::string want = c.contains("error") ? c.at("error").get<std::string>() : std::to_string(c.at("alt").get<int>());
    check(r, got == want, "alt_choice " + c.dump() + ": " + got);
  }
  // negotiation
  const auto negotiation = [&](const uvc::UvcDescriptors &of, const json &c) {
    Replay ep0(c.at("requests"));
    const json &m = c.at("mode");
    std::string got;
    json result;
    try {
      const uvc::Negotiated n = uvc::negotiate(ep0, of, m.at("fourcc"), m.at("width"), m.at("height"),
                                               m.at("fps").get<double>(), speed_of(c.at("speed")), "/dev/bus/usb/001/002");
      result = {{"format_index", n.format.index},
                {"frame_index", n.frame.index},
                {"frame_interval", n.probe.dwFrameInterval},
                {"max_frame_size", n.max_frame_size()},
                {"max_payload_transfer_size", n.probe.dwMaxPayloadTransferSize},
                {"committed_hex", hex(n.probe.pack(static_cast<size_t>(uvc::probe_size(of.bcd_uvc))))},
                {"alt", n.alt ? json(n.alt->alt) : json(nullptr)},
                {"transfer", n.transfer},
                {"packet_size", n.packet_size},
                {"packets_per_urb", n.packets},
                {"urbs", n.urbs}};
    } catch (const depz::detail::DepzError &e) {
      got = code_name(e.code());
    }
    bool ok = ep0.mismatch.empty() && ep0.done();
    if (c.contains("error")) {
      ok = ok && got == c.at("error").get<std::string>();
    } else {
      for (auto it = c.at("result").begin(); it != c.at("result").end(); ++it)
        ok = ok && result.contains(it.key()) && result.at(it.key()) == it.value();
    }
    check(r, ok, "negotiation '" + c.at("what").get<std::string>() + "': " + (got.empty() ? result.dump() : got) + " " + ep0.mismatch);
  };
  for (const json &c : doc.at("negotiation")) negotiation(u, c);
  // a frame size in several frame descriptors: found by its rate too
  for (const auto &[family, w] : doc.at("fast_modes").items()) {
    const uvc::UvcDescriptors fast = uvc::parse_descriptors(unhex(w.at("descriptors_hex")));
    for (const json &m : w.at("found")) {
      const uvc::Mode got = uvc::find_mode(fast, "MJPG", m.at("width"), m.at("height"), m.at("fps"));
      check(r, got.format->index == m.at("format_index") && got.frame->index == m.at("frame_index") &&
                   got.interval == m.at("frame_interval"),
            "find_mode of a " + family + " " + m.dump() + ": frame " + std::to_string(got.frame->index) + ", interval " +
                std::to_string(got.interval));
    }
    // and asked for with that frame's index and the mode's own interval
    for (const json &c : w.at("negotiation")) negotiation(fast, c);
  }
  // reassembly
  for (const json &c : doc.at("reassembly")) {
    uvc::PayloadDecoder dec(c.at("max_frame_size").get<uint32_t>(), c.at("compressed").get<bool>(),
                            c.at("meta_capacity").get<size_t>(),
                            c.contains("max_payload_size") ? c.at("max_payload_size").get<uint32_t>() : 0);
    if (c.at("transfer") == "iso") {
      for (const json &p : c.at("packets"))
        dec.iso_packet(unhex(p.at("data_hex")), p.at("status").get<int>(), p.at("host_ns").get<int64_t>());
    } else {
      for (const json &t : c.at("transfers"))
        dec.bulk_transfer(unhex(t.at("data_hex")), t.at("urb_length").get<size_t>(), t.at("host_ns").get<int64_t>());
    }
    json frames = json::array();
    for (const uvc::DecodedFrame &f : dec.take())
      frames.push_back({{"data_hex", hex(f.data)},
                        {"sequence", f.sequence},
                        {"ts_ns", f.ts_ns},
                        {"error", f.error},
                        {"meta_hex", hex(f.meta)},
                        {"meta_error", f.meta_error}});
    check(r, frames == c.at("frames") && dec.invalid() == c.at("invalid").get<int64_t>(),
          "reassembly '" + c.at("what").get<std::string>() + "': " + frames.dump().substr(0, 400));
  }
  // errors
  for (const json &c : doc.at("errors")) {
    const auto e = uvc::usb_error(c.at("errno").get<int>(), "stream", "/dev/bus/usb/001/002", c.at("streaming").get<bool>());
    const json details = json::parse(e.details());
    check(r,
          code_name(e.code()) == c.at("code").get<std::string>() && details.at("device") == "/dev/bus/usb/001/002" &&
              details.at("os_id") == "/dev/bus/usb/001/002" && details.at("errno") == c.at("errno"),
          "errors " + c.at("errno_name").get<std::string>() + ": " + code_name(e.code()));
  }
  // controls
  for (const json &c : doc.at("controls")) {
    const std::string name = c.at("name");
    const auto req = uvc::control_request(u, name);
    const auto *row = depz::platform::control_row(name);
    json got = req ? json{{"w_value", req->w_value},
                          {"w_index", req->w_index},
                          {"size", req->size},
                          {"signed", req->is_signed},
                          {"half", req->half >= 0 ? json(req->half) : json(nullptr)}}
                   : json(nullptr);
    const bool storage = row != nullptr && row->storage[0] != '\0';
    check(r, got == c.at("request") && storage == c.at("storage").get<bool>(), "controls " + name + ": " + got.dump());
  }
  // auto_exposure
  for (auto it = doc.at("auto_exposure").at("v4l2_to_uvc").begin(); it != doc.at("auto_exposure").at("v4l2_to_uvc").end(); ++it) {
    const int64_t v = std::stoll(it.key()), want = it.value().get<int64_t>();
    const auto got = uvc::ae_v4l2_to_uvc(v);
    check(r, got && *got == want && uvc::ae_uvc_to_v4l2(want) == v, "auto_exposure " + it.key());
  }
  run_app_devices(doc.at("app_devices"), r);
  return r;
}

#else

Result run_usbfs(const std::filesystem::path &contracts) {
  const json doc = load(contracts / "usbfs" / "vectors.json");
  Result r;
  r.skipped = 1 + doc.at("alt_choice").size() + doc.at("negotiation").size() + doc.at("reassembly").size() +
              doc.at("errors").size() + doc.at("controls").size() + doc.at("auto_exposure").at("v4l2_to_uvc").size() + 2;
  r.notes.push_back("the usbfs backend is Linux's and Android's: skipped on this system");
  run_app_devices(doc.at("app_devices"), r);
  return r;
}

#endif

}  // namespace depz::parity
