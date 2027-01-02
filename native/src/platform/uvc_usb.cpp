// SPDX-License-Identifier: Apache-2.0
//
// uvc_usb.hpp: the reference's platform/uvc_usb.py and usbfs.usb_error, without system calls.
#include "platform/uvc_usb.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>

#include <nlohmann/json.hpp>

#include "platform/camera_controls.hpp"
#include "platform/capture_stream.hpp"

namespace depz::platform::uvc {

using depz::detail::DepzError;
using nlohmann::json;

namespace {

constexpr uint8_t CC_VIDEO = 0x0E, SC_VIDEOCONTROL = 0x01, SC_VIDEOSTREAMING = 0x02;
constexpr uint8_t DT_DEVICE = 1, DT_INTERFACE = 4, DT_ENDPOINT = 5, DT_CS_INTERFACE = 0x24,
                  DT_SS_ENDPOINT_COMPANION = 0x30;
constexpr uint8_t VC_HEADER = 0x01, VC_INPUT_TERMINAL = 0x02, VC_PROCESSING_UNIT = 0x05, VC_EXTENSION_UNIT = 0x06;
constexpr uint8_t VS_INPUT_HEADER = 0x01, VS_FORMAT_UNCOMPRESSED = 0x04, VS_FRAME_UNCOMPRESSED = 0x05,
                  VS_FORMAT_MJPEG = 0x06, VS_FRAME_MJPEG = 0x07;
constexpr uint16_t ITT_CAMERA = 0x0201;
constexpr uint8_t FID = 0x01, EOF_ = 0x02, PTS = 0x04, SCR = 0x08, ERR = 0x40;

uint8_t u8(const Bytes &b, size_t i) { return static_cast<uint8_t>(b[i]); }
uint16_t le16(const Bytes &b, size_t i) { return static_cast<uint16_t>(u8(b, i) | (u8(b, i + 1) << 8)); }
uint32_t le32(const Bytes &b, size_t i) {
  return static_cast<uint32_t>(u8(b, i)) | (static_cast<uint32_t>(u8(b, i + 1)) << 8) |
         (static_cast<uint32_t>(u8(b, i + 2)) << 16) | (static_cast<uint32_t>(u8(b, i + 3)) << 24);
}
uint64_t le_bits(const Bytes &b, size_t from, size_t count) {  // little-endian, at most 8 bytes counted
  uint64_t v = 0;
  for (size_t k = 0; k < count && k < 8 && from + k < b.size(); k++) v |= static_cast<uint64_t>(u8(b, from + k)) << (8 * k);
  return v;
}
void put16(Bytes &b, uint16_t v) {
  b.push_back(static_cast<char>(v & 0xFF));
  b.push_back(static_cast<char>(v >> 8));
}
void put32(Bytes &b, uint32_t v) {
  for (int k = 0; k < 4; k++) b.push_back(static_cast<char>((v >> (8 * k)) & 0xFF));
}
std::string hex4(unsigned v) {
  char s[8];
  std::snprintf(s, sizeof s, "%04x", v & 0xFFFF);
  return s;
}
bool stall(int e) { return e == EPIPE || e == EPROTO || e == EILSEQ || e == ETIMEDOUT; }

}  // namespace

// ---- descriptors -------------------------------------------------------------------

int AltSetting::bytes_per_interval(int speed) const {
  if ((speed == SPEED_SUPER || speed == SPEED_SUPER_PLUS) && ss_bytes_per_interval) return *ss_bytes_per_interval;
  const int size = max_packet & 0x7FF;
  if (speed == SPEED_HIGH) return size * (1 + ((max_packet >> 11) & 3));
  return size;
}

bool UvcDescriptors::iso() const {
  return std::any_of(alts.begin(), alts.end(), [](const AltSetting &a) { return a.transfer == "iso"; });
}

int UvcDescriptors::max_bytes_per_interval(int speed) const {
  int m = 0;
  for (const AltSetting &a : alts) m = std::max(m, a.bytes_per_interval(speed));
  return m;
}

UvcDescriptors parse_descriptors(const Bytes &blob) {
  if (blob.size() < 18 || u8(blob, 0) < 18 || u8(blob, 1) != DT_DEVICE)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "not the descriptors of a USB device");
  UvcDescriptors u;
  u.vid = hex4(le16(blob, 8));
  u.pid = hex4(le16(blob, 10));
  u.bcd_device = le16(blob, 12);
  u.i_manufacturer = u8(blob, 14);
  u.i_product = u8(blob, 15);
  u.i_serial = u8(blob, 16);
  std::optional<int> vc_if, vs_if, vs_endpoint;
  struct Cur {
    int iface, alt, sub;
  };
  std::optional<Cur> cur;
  std::optional<UvcFormat> fmt;
  std::vector<AltSetting> alts;
  auto close_format = [&] {
    if (fmt) u.formats.push_back(std::move(*fmt));
    fmt.reset();
  };
  size_t i = 18;
  const size_t n = blob.size();
  while (i + 2 <= n) {
    const size_t ln = u8(blob, i);
    const uint8_t dt = u8(blob, i + 1);
    if (ln < 2 || i + ln > n) break;
    const Bytes d = blob.substr(i, ln);
    if (dt == DT_INTERFACE && ln >= 9) {
      if (u8(d, 5) == CC_VIDEO && (u8(d, 6) == SC_VIDEOCONTROL || u8(d, 6) == SC_VIDEOSTREAMING)) {
        cur = Cur{u8(d, 2), u8(d, 3), u8(d, 6)};
        if (u8(d, 6) == SC_VIDEOCONTROL && !vc_if) {
          vc_if = u8(d, 2);
          u.vc_string = u8(d, 8);
        } else if (u8(d, 6) == SC_VIDEOSTREAMING && !vs_if) {
          vs_if = u8(d, 2);
        }
      } else {
        cur.reset();
      }
    } else if (dt == DT_CS_INTERFACE && cur && ln >= 3) {
      const uint8_t sub = u8(d, 2);
      if (cur->sub == SC_VIDEOCONTROL && vc_if && cur->iface == *vc_if) {
        if (sub == VC_HEADER && ln >= 5) {
          u.bcd_uvc = le16(d, 3);
        } else if (sub == VC_INPUT_TERMINAL && ln >= 8 && le16(d, 4) == ITT_CAMERA && !u.camera_terminal) {
          const size_t size = ln >= 15 ? u8(d, 14) : 0;
          u.camera_terminal = std::make_pair(static_cast<int>(u8(d, 3)), le_bits(d, 15, size));
        } else if (sub == VC_PROCESSING_UNIT && ln >= 8 && !u.processing_unit) {
          const size_t size = u8(d, 7);
          u.processing_unit = std::make_pair(static_cast<int>(u8(d, 3)), le_bits(d, 8, size));
        } else if (sub == VC_EXTENSION_UNIT && ln >= 24) {
          u.extension_units.emplace_back(u8(d, 3), d.substr(4, 16));
        }
      } else if (cur->sub == SC_VIDEOSTREAMING && vs_if && cur->iface == *vs_if) {
        if (sub == VS_INPUT_HEADER && ln >= 7 && !vs_endpoint) {
          vs_endpoint = u8(d, 6);
        } else if (sub == VS_FORMAT_MJPEG && ln >= 5) {
          close_format();
          fmt = UvcFormat{u8(d, 3), "MJPG", true, {}};
        } else if (sub == VS_FORMAT_UNCOMPRESSED && ln >= 21) {
          close_format();
          const Bytes code = d.substr(5, 4);
          std::string fourcc;
          if (code == "YUY2") fourcc = "YUYV";
          else if (code == "NV12") fourcc = "NV12";
          else if (code == "UYVY") fourcc = "UYVY";
          else
            for (char c : code) fourcc += (static_cast<unsigned char>(c) < 0x80) ? c : '?';
          fmt = UvcFormat{u8(d, 3), fourcc, false, {}};
        } else if ((sub == VS_FRAME_MJPEG || sub == VS_FRAME_UNCOMPRESSED) && ln >= 26 && fmt) {
          UvcFrame f;
          f.index = u8(d, 3);
          f.width = le16(d, 5);
          f.height = le16(d, 7);
          f.max_buffer = le32(d, 17);
          f.default_interval = le32(d, 21);
          const int kinds = u8(d, 25);
          if (kinds == 0 && ln >= 38) {
            f.intervals = {le32(d, 26), le32(d, 30), le32(d, 34)};
            f.continuous = true;
          } else {
            const size_t count = std::min<size_t>(kinds, (ln - 26) / 4);
            for (size_t k = 0; k < count; k++) f.intervals.push_back(le32(d, 26 + 4 * k));
          }
          fmt->frames.push_back(std::move(f));
        }
      }
    } else if (dt == DT_ENDPOINT && ln >= 7 && cur && cur->sub == SC_VIDEOSTREAMING && vs_if && cur->iface == *vs_if) {
      const int kind = u8(d, 3) & 0x03;
      if ((kind == 1 || kind == 2) && (u8(d, 2) & 0x80))
        alts.push_back(AltSetting{cur->alt, u8(d, 2), kind == 1 ? "iso" : "bulk", le16(d, 4), u8(d, 6), std::nullopt});
    } else if (dt == DT_SS_ENDPOINT_COMPANION && ln >= 6 && !alts.empty() && cur && vs_if && cur->iface == *vs_if &&
               alts.back().alt == cur->alt) {
      alts.back().ss_bytes_per_interval = le16(d, 4);
    }
    i += ln;
  }
  close_format();
  if (!vc_if || !vs_if)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "not a UVC camera (no VideoControl and VideoStreaming interfaces)");
  if (!vs_endpoint && !alts.empty()) vs_endpoint = alts.front().endpoint;
  for (const AltSetting &a : alts)
    if (vs_endpoint && a.endpoint == *vs_endpoint) u.alts.push_back(a);
  if (!vs_endpoint || u.alts.empty())
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the UVC camera has no streaming endpoint");
  u.vc_interface = *vc_if;
  u.vs_interface = *vs_if;
  u.vs_endpoint = *vs_endpoint;
  return u;
}

std::optional<std::string> read_string(Endpoint0 &ep0, int index, int langid) {
  if (index == 0) return std::nullopt;
  Bytes d;
  try {
    d = ep0.control(STD_IN_DEVICE, REQ_GET_DESCRIPTOR, static_cast<uint16_t>((DT_STRING << 8) | index),
                    static_cast<uint16_t>(langid), {}, 255);
  } catch (const UsbOsError &e) {
    if (stall(e.err)) return std::nullopt;
    throw;
  }
  if (d.size() < 2 || u8(d, 1) != DT_STRING) return std::nullopt;
  const size_t end = std::min<size_t>(u8(d, 0), d.size());
  // UTF-16-LE to UTF-8 ("replace": a lone surrogate becomes U+FFFD)
  std::string out;
  auto put = [&](uint32_t cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  };
  size_t k = 2;
  for (; k + 1 < end; k += 2) {
    uint32_t c = le16(d, k);
    if (c >= 0xD800 && c < 0xDC00 && k + 3 < end) {
      const uint32_t lo = le16(d, k + 2);
      if (lo >= 0xDC00 && lo < 0xE000) {
        put(0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00));
        k += 2;
        continue;
      }
    }
    put(c >= 0xD800 && c < 0xE000 ? 0xFFFD : c);
  }
  if (k < end) put(0xFFFD);  // an odd last byte
  while (!out.empty() && out.back() == '\0') out.pop_back();
  return out;
}

int read_langid(Endpoint0 &ep0) {
  Bytes d;
  try {
    d = ep0.control(STD_IN_DEVICE, REQ_GET_DESCRIPTOR, DT_STRING << 8, 0, {}, 255);
  } catch (const UsbOsError &e) {
    if (stall(e.err)) return 0x0409;
    throw;
  }
  return d.size() >= 4 ? le16(d, 2) : 0x0409;
}

// ---- negotiation ---------------------------------------------------------------------

int probe_size(int bcd_uvc) { return bcd_uvc < 0x0110 ? 26 : bcd_uvc < 0x0150 ? 34 : 48; }

Bytes Probe::pack(size_t size) const {
  Bytes b;
  put16(b, bmHint);
  b.push_back(static_cast<char>(bFormatIndex));
  b.push_back(static_cast<char>(bFrameIndex));
  put32(b, dwFrameInterval);
  put16(b, wKeyFrameRate);
  put16(b, wPFrameRate);
  put16(b, wCompQuality);
  put16(b, wCompWindowSize);
  put16(b, wDelay);
  put32(b, dwMaxVideoFrameSize);
  put32(b, dwMaxPayloadTransferSize);
  b += rest;
  b.resize(std::max(b.size(), size), '\0');
  b.resize(size);
  return b;
}

Probe Probe::unpack(const Bytes &data) {
  Bytes d = data;
  if (d.size() < 26) d.resize(26, '\0');
  Probe p;
  p.bmHint = le16(d, 0);
  p.bFormatIndex = u8(d, 2);
  p.bFrameIndex = u8(d, 3);
  p.dwFrameInterval = le32(d, 4);
  p.wKeyFrameRate = le16(d, 8);
  p.wPFrameRate = le16(d, 10);
  p.wCompQuality = le16(d, 12);
  p.wCompWindowSize = le16(d, 14);
  p.wDelay = le16(d, 16);
  p.dwMaxVideoFrameSize = le32(d, 18);
  p.dwMaxPayloadTransferSize = le32(d, 22);
  p.rest = d.substr(26);
  return p;
}

uint32_t frame_interval(const UvcFrame &frame, double fps) {
  const int64_t want = fps > 0 ? static_cast<int64_t>(std::nearbyint(1e7 / fps)) : frame.default_interval;
  if (frame.continuous) {
    const int64_t lo = frame.intervals[0], hi = frame.intervals[1];
    int64_t step = frame.intervals[2];
    if (want <= lo) return static_cast<uint32_t>(lo);
    if (want >= hi) return static_cast<uint32_t>(hi);
    step = std::max<int64_t>(1, step);
    return static_cast<uint32_t>(lo + (want - lo + step / 2) / step * step);
  }
  if (frame.intervals.empty()) return frame.default_interval;
  uint32_t best = frame.intervals.front();
  for (uint32_t v : frame.intervals) {
    const int64_t dv = std::llabs(static_cast<int64_t>(v) - want), db = std::llabs(static_cast<int64_t>(best) - want);
    if (dv < db || (dv == db && v < best)) best = v;
  }
  return best;
}

Mode find_mode(const UvcDescriptors &uvc, const std::string &fourcc, int width, int height, double fps) {
  std::string want = fourcc;
  for (char &c : want) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  // a size may be there in several frames, each with rates of its own: the nearest rate, the first of equals
  std::optional<Mode> best;
  double best_off = 0;
  for (const UvcFormat &f : uvc.formats) {
    if (f.fourcc != want) continue;
    for (const UvcFrame &fr : f.frames) {
      if (fr.width != width || fr.height != height) continue;
      const uint32_t interval = frame_interval(fr, fps);
      const double off = fps > 0 ? std::abs(static_cast<double>(interval) - 1e7 / fps) : 0;
      if (!best || off < best_off) {
        best = Mode{&f, &fr, interval};
        best_off = off;
      }
    }
  }
  if (best) return *best;
  throw DepzError(DEPZ_E_MODE_NOT_OFFERED,
                  "the camera offers no " + want + " " + std::to_string(width) + "x" + std::to_string(height),
                  json{{"fourcc", want}, {"width", width}, {"height", height}}.dump());
}

namespace {

Probe fixup(const UvcDescriptors &uvc, Probe p) {
  const UvcFormat *fmt = nullptr;
  for (const UvcFormat &f : uvc.formats)
    if (f.index == p.bFormatIndex) {
      fmt = &f;
      break;
    }
  const UvcFrame *fr = nullptr;
  if (fmt)
    for (const UvcFrame &x : fmt->frames)
      if (x.index == p.bFrameIndex) {
        fr = &x;
        break;
      }
  if (fr && (!fmt->compressed || (p.dwMaxVideoFrameSize == 0 && uvc.bcd_uvc < 0x0110)))
    p.dwMaxVideoFrameSize = fr->max_buffer;
  if ((p.dwMaxPayloadTransferSize & 0xFFFF0000u) == 0xFFFF0000u) p.dwMaxPayloadTransferSize &= 0x0000FFFFu;
  return p;
}

std::string fps_3g(double fps) {
  char s[32];
  std::snprintf(s, sizeof s, "%.3g", fps);
  return s;
}

}  // namespace

AltSetting choose_alt(const UvcDescriptors &uvc, uint32_t bandwidth, int speed) {
  const int64_t need = bandwidth ? bandwidth : 1;
  const AltSetting *best = nullptr;
  for (const AltSetting &a : uvc.alts) {
    if (a.transfer != "iso" || a.alt == 0) continue;
    const int size = a.bytes_per_interval(speed);
    if (size >= need && (!best || size < best->bytes_per_interval(speed))) best = &a;
  }
  if (!best) {
    const int m = uvc.max_bytes_per_interval(speed);
    throw DepzError(DEPZ_E_USB_BANDWIDTH,
                    "no alternate setting carries " + std::to_string(need) + " bytes per interval (the largest carries " +
                        std::to_string(m) + ")",
                    json{{"bandwidth", need}, {"max_bytes_per_interval", m}}.dump());
  }
  return *best;
}

Negotiated negotiate(Endpoint0 &ep0, const UvcDescriptors &uvc, const std::string &fourcc, int width, int height,
                     double fps, int speed, const std::string &device) {
  const Mode m = find_mode(uvc, fourcc, width, height, fps);
  const UvcFormat &fmt = *m.format;
  const UvcFrame &frame = *m.frame;
  const size_t size = static_cast<size_t>(probe_size(uvc.bcd_uvc));
  Probe probe;
  probe.bmHint = 1;
  probe.bFormatIndex = static_cast<uint8_t>(fmt.index);
  probe.bFrameIndex = static_cast<uint8_t>(frame.index);
  probe.dwFrameInterval = m.interval;
  const int maxpsize = uvc.max_bytes_per_interval(speed);
  std::vector<int> alt_numbers{0};
  for (const AltSetting &a : uvc.alts)
    if (std::find(alt_numbers.begin(), alt_numbers.end(), a.alt) == alt_numbers.end()) alt_numbers.push_back(a.alt);
  const size_t n_alts = alt_numbers.size();
  const uint16_t vs = static_cast<uint16_t>(uvc.vs_interface);
  auto request = [&](uint8_t type, uint8_t req, uint8_t selector, const Bytes &out) {
    return ep0.control(type, req, static_cast<uint16_t>(selector << 8), vs, out,
                       (type & 0x80) ? static_cast<uint16_t>(size) : 0);
  };
  std::string step = "probe";
  try {
    request(CLASS_OUT, SET_CUR, VS_PROBE_CONTROL, probe.pack(size));
    step = "probe minimum";
    const Probe pmin = Probe::unpack(request(CLASS_IN, GET_MIN, VS_PROBE_CONTROL, {}));
    step = "probe maximum";
    const Probe pmax = Probe::unpack(request(CLASS_IN, GET_MAX, VS_PROBE_CONTROL, {}));
    probe.wCompQuality = pmax.wCompQuality;
    for (int round = 0; round < 2; round++) {
      step = "probe";
      request(CLASS_OUT, SET_CUR, VS_PROBE_CONTROL, probe.pack(size));
      step = "probe answer";
      const Bytes got = request(CLASS_IN, GET_CUR, VS_PROBE_CONTROL, {});
      if (got.size() < 26) throw UsbOsError(EPROTO, "a probe answer of " + std::to_string(got.size()) + " bytes");
      probe = fixup(uvc, Probe::unpack(got));
      if (n_alts == 1 || static_cast<int64_t>(probe.dwMaxPayloadTransferSize) <= maxpsize) break;
      probe.wKeyFrameRate = pmin.wKeyFrameRate;
      probe.wPFrameRate = pmin.wPFrameRate;
      probe.wCompQuality = pmax.wCompQuality;
      probe.wCompWindowSize = pmin.wCompWindowSize;
    }
    if (probe.bFormatIndex != fmt.index || probe.bFrameIndex != frame.index)
      throw DepzError(DEPZ_E_MODE_NOT_OFFERED,
                      "the camera answered format " + std::to_string(probe.bFormatIndex) + " frame " +
                          std::to_string(probe.bFrameIndex) + " to a probe of format " + std::to_string(fmt.index) +
                          " frame " + std::to_string(frame.index) + " (" + fmt.fourcc + " " +
                          std::to_string(frame.width) + "x" + std::to_string(frame.height) + ")",
                      json{{"device", device}, {"os_id", device}}.dump());
    step = "commit";
    request(CLASS_OUT, SET_CUR, VS_COMMIT_CONTROL, probe.pack(size));
  } catch (const UsbOsError &e) {
    if (stall(e.err) || e.err == EINVAL)
      throw DepzError(DEPZ_E_MODE_NOT_OFFERED,
                      "the camera refused the " + step + " of " + fmt.fourcc + " " + std::to_string(frame.width) + "x" +
                          std::to_string(frame.height) + " @ " + fps_3g(1e7 / m.interval) + " fps (" +
                          errno_text(e.err) + ")",
                      json{{"device", device}, {"os_id", device}, {"errno", e.err}}.dump());
    throw usb_error(e.err, step, device);
  }
  Negotiated n;
  n.format = fmt;
  n.frame = frame;
  n.probe = probe;
  if (uvc.iso()) {
    const AltSetting alt = choose_alt(uvc, probe.dwMaxPayloadTransferSize, speed);
    const int psize = alt.bytes_per_interval(speed);
    const int64_t want = (static_cast<int64_t>(probe.dwMaxVideoFrameSize) + psize - 1) / psize;
    n.alt = alt;
    n.endpoint = alt.endpoint;
    n.transfer = "iso";
    n.packet_size = psize;
    const int whole = static_cast<int>(std::min<int64_t>(UVC_MAX_PACKETS, std::max<int64_t>(1, want)));
    n.packets = std::min(whole, std::max(1, URB_MAX_BYTES / psize));
    n.urbs = (UVC_URBS * whole + n.packets - 1) / n.packets;  // as many packets in flight as uvcvideo has
    n.urb_bytes = n.packets * psize;
    return n;
  }
  const AltSetting &bulk = uvc.alts.front();
  const int psize = bulk.max_packet & 0x7FF;
  if (psize == 0) throw DepzError(DEPZ_E_MODE_NOT_OFFERED, "the camera's streaming endpoint takes packets of 0 bytes");
  const int64_t want = (static_cast<int64_t>(probe.dwMaxPayloadTransferSize) + psize - 1) / psize;
  n.endpoint = bulk.endpoint;
  n.transfer = "bulk";
  n.packet_size = psize;
  n.packets = static_cast<int>(std::min<int64_t>(UVC_MAX_PACKETS, std::max<int64_t>(1, want)));
  n.urb_bytes = n.packets * psize;
  return n;
}

int64_t urb_cost(const Negotiated &n) {
  return n.urb_bytes + (n.transfer == "iso" ? 16 * static_cast<int64_t>(n.packets) : 0) + 1024;
}

int queue_urbs(const Negotiated &n, int speed, int64_t room) {
  int64_t urbs;
  if (n.alt) {
    // a service interval: 2^(bInterval - 1) frames of 1 ms at full speed, microframes of 125 us above it
    const int64_t unit = speed == SPEED_FULL || speed == SPEED_LOW ? 1'000'000 : 125'000;
    const int64_t each = (unit << (std::clamp(n.alt->interval, 1, 16) - 1)) * n.packets;
    urbs = (QUEUE_NS + each - 1) / each + 1;
  } else {
    // bulk has no fixed time: the most the pictures of QUEUE_NS can be
    const int64_t period = std::max<int64_t>(1, n.probe.dwFrameInterval) * 100;
    const int64_t pictures = (QUEUE_NS + period - 1) / period;
    urbs = (pictures * n.max_frame_size() + n.urb_bytes - 1) / n.urb_bytes + 1;
  }
  return static_cast<int>(std::max<int64_t>(n.urbs, std::min(urbs, room / urb_cost(n))));
}

// ---- payloads into frames ---------------------------------------------------------

PayloadDecoder::PayloadDecoder(uint32_t max_frame_size, bool compressed, size_t meta_capacity,
                               uint32_t max_payload_size)
    : max_frame_size_(max_frame_size),
      compressed_(compressed),
      meta_capacity_(meta_capacity),
      max_payload_size_(max_payload_size) {}

std::vector<DecodedFrame> PayloadDecoder::take() {
  std::vector<DecodedFrame> out;
  out.swap(out_);
  return out;
}

void PayloadDecoder::next() {
  if (!compressed_ && buf_.data.size() != max_frame_size_) buf_.error = true;
  out_.push_back(DecodedFrame{std::move(buf_.data), buf_.sequence, buf_.ts_ns, buf_.error, std::move(meta_),
                              meta_error_ || buf_.error});
  buf_ = Buffer{};
  meta_.clear();
  meta_error_ = false;
}

int PayloadDecoder::start(const Bytes &data, int64_t host_ns) {
  if (data.size() < 2 || u8(data, 0) < 2 || u8(data, 0) > data.size()) {
    invalid_++;
    return -EINVAL;
  }
  const int header_len = u8(data, 0), fid = u8(data, 1) & FID;
  if (last_fid_ != fid) sequence_ = (sequence_ + 1) & 0xFFFFFFFF;
  if (u8(data, 1) & ERR) buf_.error = true;
  if (!buf_.active) {
    if (fid == last_fid_) return -ENODATA;
    buf_.sequence = sequence_;
    buf_.ts_ns = host_ns;
    buf_.active = true;
  }
  if (fid != last_fid_ && !buf_.data.empty()) {
    buf_.ready = true;
    sequence_ = (sequence_ - 1) & 0xFFFFFFFF;  // counted again with the next call
    return -EAGAIN;
  }
  last_fid_ = fid;
  return header_len;
}

void PayloadDecoder::meta_record(const Bytes &data, int header_len, int64_t host_ns) {
  if (header_len == 2) return;
  if (static_cast<int64_t>(meta_capacity_) - static_cast<int64_t>(meta_.size()) < header_len + 10) {
    meta_error_ = true;
    return;
  }
  const bool has_pts = u8(data, 1) & PTS, has_scr = u8(data, 1) & SCR;
  const size_t len_std = 2 + (has_pts ? 4 : 0) + (has_scr ? 6 : 0);
  auto slice = [&](size_t a, size_t b) { return a < data.size() ? data.substr(a, std::min(b, data.size()) - a) : Bytes(); };
  const Bytes scr = has_pts ? slice(6, 12) : slice(2, 8);
  if (!has_scr || scr == last_scr_) return;
  last_scr_ = scr;
  Bytes rest = slice(2, len_std);
  for (int k = 0; k < 8; k++) meta_.push_back(static_cast<char>((static_cast<uint64_t>(host_ns) >> (8 * k)) & 0xFF));
  put16(meta_, 0);
  meta_.push_back(data[0]);
  meta_.push_back(data[1]);
  meta_ += rest;
  meta_.append(len_std - 2 - rest.size(), '\0');
}

void PayloadDecoder::data(const Bytes &payload) {
  if (payload.empty()) return;
  const int64_t room = static_cast<int64_t>(max_frame_size_) - static_cast<int64_t>(buf_.data.size());
  buf_.data += payload.substr(0, static_cast<size_t>(std::max<int64_t>(0, room)));
  if (static_cast<int64_t>(payload.size()) > room) {
    buf_.error = true;
    buf_.ready = true;
  }
}

void PayloadDecoder::end(const Bytes &d) {
  if ((u8(d, 1) & EOF_) && !buf_.data.empty()) buf_.ready = true;
}

void PayloadDecoder::iso_packet(const Bytes &d, int status, int64_t host_ns) {
  if (status < 0) {
    buf_.error = true;
    return;
  }
  int ret;
  while ((ret = start(d, host_ns)) == -EAGAIN) next();
  if (ret < 0) return;
  meta_record(d, ret, host_ns);
  data(d.substr(static_cast<size_t>(ret)));
  end(d);
  if (buf_.ready) next();
}

void PayloadDecoder::bulk_transfer(const Bytes &d, size_t transfer_length, int64_t host_ns) {
  if (d.empty() && bulk_header_.empty()) return;
  bulk_payload_ += d.size();
  Bytes mem = d;
  if (bulk_header_.empty() && !bulk_skip_) {
    int ret;
    while ((ret = start(mem, host_ns)) == -EAGAIN) next();
    if (ret < 0) {
      bulk_skip_ = true;
    } else {
      bulk_header_ = mem.substr(0, static_cast<size_t>(ret));
      meta_record(mem, ret, host_ns);
      mem = mem.substr(static_cast<size_t>(ret));
    }
  }
  if (!bulk_skip_) data(mem);
  if (d.size() < transfer_length || bulk_payload_ >= max_payload_size_) {
    if (!bulk_skip_) {
      end(bulk_header_);
      if (buf_.ready) next();
    }
    bulk_header_.clear();
    bulk_skip_ = false;
    bulk_payload_ = 0;
  }
}

// ---- controls -----------------------------------------------------------------------

std::optional<ControlRequest> control_request(const UvcDescriptors &uvc, const std::string &name) {
  const ControlRow *row = control_row(name);
  if (row == nullptr) return std::nullopt;
  const auto &unit = std::string(row->unit) == "processing" ? uvc.processing_unit : uvc.camera_terminal;
  if (!unit) return std::nullopt;
  ControlRequest r;
  r.w_value = static_cast<uint16_t>(row->selector << 8);
  r.w_index = static_cast<uint16_t>((unit->first << 8) | uvc.vc_interface);
  r.size = row->half >= 0 ? 8 : row->size;
  r.is_signed = row->is_signed;
  r.half = row->half;
  return r;
}

std::optional<int64_t> ae_v4l2_to_uvc(int64_t v) {
  switch (v) {
    case 0: return 0x02;
    case 1: return 0x01;
    case 2: return 0x04;
    case 3: return 0x08;
    default: return std::nullopt;
  }
}

int64_t ae_uvc_to_v4l2(int64_t v) {
  switch (v) {
    case 0x02: return 0;
    case 0x01: return 1;
    case 0x04: return 2;
    case 0x08: return 3;
    default: return v;
  }
}

// ---- errors ------------------------------------------------------------------------

DepzError usb_error(int err, const std::string &what, const std::string &device, bool streaming) {
  json details = {{"device", device}, {"os_id", device}, {"errno", err}};
  const std::string sys = what + ": " + errno_text(err);
  if (err == EACCES || err == EPERM)
    return DepzError(DEPZ_E_CAMERA_PERMISSION_DENIED, "no permission to use the USB device " + device + " (" + sys + ")",
                     details.dump());
  if (err == ENODEV || err == ENOENT || err == ENXIO || err == ESHUTDOWN) {
    if (streaming)
      return DepzError(DEPZ_E_CAPTURE_STOPPED,
                       "the camera " + device + " was unplugged while streaming (" + sys + ")", details.dump());
    return DepzError(DEPZ_E_CAMERA_NOT_FOUND, "the camera " + device + " is gone (" + sys + ")", details.dump());
  }
  if (err == EBUSY) {
    details["attempts"] = 1;
    details["reason"] = "in_use";
    return DepzError(DEPZ_E_CAMERA_BUSY, "the camera " + device + " is used by another program (" + sys + ")",
                     details.dump());
  }
  if (err == ENOSPC)
    return DepzError(DEPZ_E_USB_BANDWIDTH, "not enough USB bandwidth for the camera " + device + " (" + sys + ")",
                     details.dump());
  if (err == ENOMEM)
    return DepzError(DEPZ_E_IO_ERROR,
                     "the system has no memory left for the camera's USB transfers: close other apps or programs "
                     "and start the camera again; if it happens again, restart the device (" + device + ", " + sys + ")",
                     details.dump());
  return DepzError(DEPZ_E_IO_ERROR, "USB request failed on " + device + " (" + sys + ")", details.dump());
}

}  // namespace depz::platform::uvc
