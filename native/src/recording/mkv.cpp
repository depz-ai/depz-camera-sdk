// SPDX-License-Identifier: Apache-2.0
//
// Matroska / EBML for DEPZ recordings: see mkv.hpp. Element ids and layout:
// RFC 9559 (Matroska) and RFC 8794 (EBML).
#include "recording/mkv.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <random>
#include <string_view>

#include "common/abi.hpp"
#include "common/file64.hpp"
#include "common/u8path.hpp"

namespace depz::recording {

using depz::detail::DepzError;
using depz::detail::json_string;

namespace {

// ---- element ids --------------------------------------------------------------------
constexpr uint32_t kEbml = 0x1A45DFA3, kEbmlVersion = 0x4286, kEbmlReadVersion = 0x42F7, kEbmlMaxIdLength = 0x42F2,
                   kEbmlMaxSizeLength = 0x42F3, kDocType = 0x4282, kDocTypeVersion = 0x4287,
                   kDocTypeReadVersion = 0x4285;
constexpr uint32_t kSegment = 0x18538067, kSeekHead = 0x114D9B74, kSeek = 0x4DBB, kSeekId = 0x53AB,
                   kSeekPosition = 0x53AC, kInfo = 0x1549A966, kTimestampScale = 0x2AD7B1, kDuration = 0x4489,
                   kMuxingApp = 0x4D80, kWritingApp = 0x5741, kSegmentUuid = 0x73A4, kTracks = 0x1654AE6B,
                   kTrackEntry = 0xAE, kTrackNumber = 0xD7, kTrackUid = 0x73C5, kTrackType = 0x83, kCodecId = 0x86,
                   kCodecPrivate = 0x63A2, kName = 0x536E, kFlagLacing = 0x9C, kFlagDefault = 0x88,
                   kLanguage = 0x22B59C, kVideo = 0xE0, kPixelWidth = 0xB0, kPixelHeight = 0xBA,
                   kColourSpace = 0x2EB524, kTags = 0x1254C367, kTag = 0x7373,
                   kTargets = 0x63C0, kTagTrackUid = 0x63C5, kTagEditionUid = 0x63C9,
                   kTagChapterUid = 0x63C4, kTagAttachmentUid = 0x63C6, kSimpleTag = 0x67C8, kTagName = 0x45A3,
                   kTagLanguage = 0x447A, kTagString = 0x4487, kAttachments = 0x1941A469, kAttachedFile = 0x61A7,
                   kFileName = 0x466E, kFileMediaType = 0x4660, kFileData = 0x465C, kFileUid = 0x46AE,
                   kCues = 0x1C53BB6B, kCuePoint = 0xBB, kCueTime = 0xB3, kCueTrackPositions = 0xB7, kCueTrack = 0xF7,
                   kCueClusterPosition = 0xF1, kCueRelativePosition = 0xF0, kCluster = 0x1F43B675,
                   kTimestamp = 0xE7, kSimpleBlock = 0xA3, kBlockGroup = 0xA0, kBlock = 0xA1, kBlockDuration = 0x9B,
                   kVoid = 0xEC;

constexpr uint64_t kUnknownSize = ~0ull;

[[noreturn]] void io_error(const std::string &path, const std::string &what) {
  throw DepzError(DEPZ_E_IO_ERROR, path + ": " + what, "{\"path\": " + json_string(path) + "}");
}

[[noreturn]] void not_matroska(const std::string &path, const std::string &what) {
  throw DepzError(DEPZ_E_RECORDING_UNSUPPORTED, path + " is no DEPZ recording (" + what + ")",
                  "{\"path\": " + json_string(path) + ", \"schema\": null}");
}

// libavformat's codec name of a Matroska codec id (the ones a recording can hold).
std::string codec_name(const std::string &id) {
  if (id == "V_MJPEG") return "mjpeg";
  if (id == "V_UNCOMPRESSED" || id == "V_MS/VFW/FOURCC") return "rawvideo";
  if (id == "S_TEXT/UTF8") return "srt";
  if (id == "S_TEXT/ASS" || id == "S_ASS" || id == "S_TEXT/SSA" || id == "S_SSA") return "ass";
  return "";
}

}  // namespace

// ---- reading ----------------------------------------------------------------------

// The parser: a cursor over the file and the element structure.
class Parse {
 public:
  Parse(MkvReader &r) : r_(r) {}

  void run() {
    uint64_t at = 0;
    bool seen_ebml = false;
    while (at < r_.size_) {
      Head h;
      if (!head(at, r_.size_, h)) break;
      if (h.id == kEbml) {
        seen_ebml = true;
        at = h.data + h.size;
        continue;
      }
      if (!seen_ebml) not_matroska(r_.path_, "no EBML header");
      if (h.id == kSegment) {
        const uint64_t end = h.size == kUnknownSize ? r_.size_ : std::min(r_.size_, h.data + h.size);
        segment(h.data, end);
        at = end;
        continue;
      }
      if (h.size == kUnknownSize) break;
      at = h.data + h.size;
    }
    if (!seen_ebml) not_matroska(r_.path_, "no EBML header");
  }

 private:
  struct Head {
    uint32_t id = 0;
    uint64_t size = 0;
    uint64_t data = 0;  // where the element's data starts
  };

  uint8_t byte(uint64_t at) {
    if (cache_at_ == UINT64_MAX || at < cache_at_ || at >= cache_at_ + cache_.size()) {
      cache_.assign(65536, '\0');
      if (depz::file64::seek(r_.f_, static_cast<int64_t>(at), SEEK_SET) != 0) io_error(r_.path_, "cannot seek");
      const size_t n = std::fread(cache_.data(), 1, cache_.size(), r_.f_);
      cache_.resize(n);
      cache_at_ = at;
      if (n == 0) return 0;
    }
    return static_cast<uint8_t>(cache_[at - cache_at_]);
  }

  std::string bytes(uint64_t at, uint64_t n) {
    std::string out(n, '\0');
    if (n == 0) return out;
    if (depz::file64::seek(r_.f_, static_cast<int64_t>(at), SEEK_SET) != 0 || std::fread(out.data(), 1, n, r_.f_) != n)
      io_error(r_.path_, "truncated element");
    return out;
  }

  // An element's id and size at `at` (inside [at, end)); false at a truncated end.
  bool head(uint64_t at, uint64_t end, Head &h) {
    if (at >= end) return false;
    const uint8_t b0 = byte(at);
    int len = 1;
    while (len <= 4 && !(b0 & (0x80 >> (len - 1)))) len++;
    if (len > 4 || at + static_cast<uint64_t>(len) > end) return false;
    uint32_t id = 0;
    for (int k = 0; k < len; k++) id = (id << 8) | byte(at + static_cast<uint64_t>(k));
    at += static_cast<uint64_t>(len);
    if (at >= end) return false;
    const uint8_t s0 = byte(at);
    int sl = 1;
    while (sl <= 8 && !(s0 & (0x80 >> (sl - 1)))) sl++;
    if (sl > 8 || at + static_cast<uint64_t>(sl) > end) return false;
    uint64_t size = s0 & (0xFF >> sl);
    bool all_ones = size == (0xFFu >> sl);
    for (int k = 1; k < sl; k++) {
      const uint8_t b = byte(at + static_cast<uint64_t>(k));
      size = (size << 8) | b;
      all_ones = all_ones && b == 0xFF;
    }
    h.id = id;
    h.size = all_ones ? kUnknownSize : size;
    h.data = at + static_cast<uint64_t>(sl);
    return true;
  }

  uint64_t uint(const Head &h) {
    uint64_t v = 0;
    for (uint64_t k = 0; k < h.size && k < 8; k++) v = (v << 8) | byte(h.data + k);
    return v;
  }
  double real(const Head &h) {
    if (h.size == 4) {
      uint32_t u = static_cast<uint32_t>(uint(h));
      float f;
      std::memcpy(&f, &u, 4);
      return f;
    }
    if (h.size == 8) {
      uint64_t u = uint(h);
      double d;
      std::memcpy(&d, &u, 8);
      return d;
    }
    return 0.0;
  }
  std::string text(const Head &h) {
    std::string s = bytes(h.data, h.size);
    const size_t nul = s.find('\0');
    if (nul != std::string::npos) s.resize(nul);
    return s;
  }

  // The children of a master element [from, end): f(head) for each, up to one cut off or
  // of an unknown size (a damaged file: only the segment and clusters may have it).
  template <class F>
  void children(uint64_t from, uint64_t end, F &&f) {
    uint64_t at = from;
    Head h;
    while (head(at, end, h)) {
      if (h.size == kUnknownSize || h.data + h.size > end) break;
      f(h);
      at = h.data + h.size;
    }
  }

  void segment(uint64_t from, uint64_t end) {
    uint64_t at = from;
    bool clusters = false;
    Head h;
    while (head(at, end, h)) {
      if (h.id == kCluster) {
        clusters = true;
        at = cluster(h, end);
        continue;
      }
      if (h.size == kUnknownSize) return;  // an element to the end: nothing after it to read
      if (!clusters && h.data + h.size > end) r_.header_cut_ = true;  // a header element past the end
      const uint64_t stop = std::min(end, h.data + h.size);
      switch (h.id) {
        case kInfo: info(h.data, stop); break;
        case kTracks: tracks(h.data, stop); break;
        case kTags: tags(h.data, stop); break;
        case kAttachments: attachments(h.data, stop); break;
        default: break;
      }
      at = h.data + h.size;
    }
    if (!clusters && at < end) r_.header_cut_ = true;  // a head cut off before any cluster
  }

  void info(uint64_t from, uint64_t end) {
    double duration = -1;
    children(from, end, [&](const Head &h) {
      if (h.id == kTimestampScale) r_.timestamp_scale_ = uint(h);
      else if (h.id == kDuration) duration = real(h);
    });
    if (duration >= 0)
      r_.duration_us_ = static_cast<int64_t>(duration * static_cast<double>(r_.timestamp_scale_) / 1000.0 + 0.5);
  }

  void tracks(uint64_t from, uint64_t end) {
    children(from, end, [&](const Head &e) {
      if (e.id != kTrackEntry) return;
      MkvTrack t;
      uint64_t type = 0;
      std::string priv;
      children(e.data, e.data + e.size, [&](const Head &h) {
        switch (h.id) {
          case kTrackNumber: t.number = uint(h); break;
          case kTrackType: type = uint(h); break;
          case kCodecId: t.codec_id = text(h); break;
          case kName: t.title = text(h); break;
          case kCodecPrivate: priv = bytes(h.data, h.size); break;
          case kVideo:
            children(h.data, h.data + h.size, [&](const Head &v) {
              if (v.id == kPixelWidth) t.width = static_cast<int32_t>(uint(v));
              else if (v.id == kPixelHeight) t.height = static_cast<int32_t>(uint(v));
              else if (v.id == kColourSpace && v.size == 4) t.fourcc = bytes(v.data, 4);
            });
            break;
          default: break;
        }
      });
      t.kind = type == 1 ? TrackKind::video : type == 0x11 ? TrackKind::subtitle : TrackKind::other;
      // V_MS/VFW/FOURCC: a BITMAPINFOHEADER, its compression at byte 16
      if (t.codec_id == "V_MS/VFW/FOURCC" && priv.size() >= 20) t.fourcc = priv.substr(16, 4);
      t.codec = codec_name(t.codec_id);
      r_.tracks_.push_back(t);
      r_.blocks_.emplace_back();
    });
  }

  void tags(uint64_t from, uint64_t end) {
    children(from, end, [&](const Head &tag) {
      if (tag.id != kTag) return;
      bool global = true;
      std::vector<std::pair<std::string, std::string>> found;
      children(tag.data, tag.data + tag.size, [&](const Head &h) {
        if (h.id == kTargets) {
          children(h.data, h.data + h.size, [&](const Head &t) {
            if ((t.id == kTagTrackUid || t.id == kTagEditionUid || t.id == kTagChapterUid ||
                 t.id == kTagAttachmentUid) && uint(t) != 0)
              global = false;
          });
        } else if (h.id == kSimpleTag) {
          std::string name, value, lang;
          children(h.data, h.data + h.size, [&](const Head &s) {
            if (s.id == kTagName) name = text(s);
            else if (s.id == kTagString) value = text(s);
            else if (s.id == kTagLanguage) lang = text(s);
          });
          // libavformat: a language other than "und" is a suffix of the key
          if (!lang.empty() && lang != "und") name += "-" + lang;
          if (!name.empty()) found.emplace_back(name, value);
        }
      });
      if (global)
        for (auto &kv : found) r_.tags_[kv.first] = kv.second;
    });
  }

  void attachments(uint64_t from, uint64_t end) {
    children(from, end, [&](const Head &a) {
      if (a.id != kAttachedFile) return;
      MkvAttachment att;
      children(a.data, a.data + a.size, [&](const Head &h) {
        if (h.id == kFileName) att.name = text(h);
        else if (h.id == kFileMediaType) att.mimetype = text(h);
        else if (h.id == kFileData) att.data = bytes(h.data, h.size);
      });
      r_.attachments_.push_back(std::move(att));
    });
  }

  // A cluster at h (its size may be unknown: then up to the next top-level element);
  // returns where the next element starts.
  uint64_t cluster(const Head &c, uint64_t segment_end) {
    const bool unknown = c.size == kUnknownSize;
    const uint64_t end = unknown ? segment_end : std::min(segment_end, c.data + c.size);
    int64_t base = 0;
    uint64_t at = c.data;
    Head h;
    while (head(at, end, h)) {
      if (unknown && (h.id == kCluster || h.id == kCues || h.id == kTags || h.id == kInfo || h.id == kTracks ||
                      h.id == kAttachments || h.id == kSeekHead))
        return at;  // the next top-level element ends an unknown-size cluster
      if (h.size == kUnknownSize || h.data + h.size > end) return end;
      if (h.id == kTimestamp) {
        base = static_cast<int64_t>(uint(h));
      } else if (h.id == kSimpleBlock) {
        add_block(h.data, h.size, base);
      } else if (h.id == kBlockGroup) {
        children(h.data, h.data + h.size, [&](const Head &b) {
          if (b.id == kBlock) add_block(b.data, b.size, base);
        });
      }
      at = h.data + h.size;
    }
    return unknown ? end : c.data + c.size;
  }

  void add_block(uint64_t at, uint64_t size, int64_t base) {
    if (size < 4) return;
    // the track number (a VINT), the relative time (int16), the flags
    const uint8_t b0 = byte(at);
    int len = 1;
    while (len <= 8 && !(b0 & (0x80 >> (len - 1)))) len++;
    if (len > 8 || static_cast<uint64_t>(len) + 3 > size) return;
    uint64_t track = b0 & (0xFF >> len);
    for (int k = 1; k < len; k++) track = (track << 8) | byte(at + static_cast<uint64_t>(k));
    const uint64_t p = at + static_cast<uint64_t>(len);
    const int16_t rel = static_cast<int16_t>((byte(p) << 8) | byte(p + 1));
    const uint8_t flags = byte(p + 2);
    if ((flags & 0x06) != 0) return;  // laced: a DEPZ recording has none (libavformat laces no video or text)
    for (size_t i = 0; i < r_.tracks_.size(); i++) {
      if (r_.tracks_[i].number != track) continue;
      MkvBlock b;
      const int64_t ticks = base + rel;
      // the time in ms: ticks of TimestampScale ns (1 ms in every DEPZ recording)
      b.time_ms = static_cast<int64_t>(ticks * static_cast<int64_t>(r_.timestamp_scale_) / 1000000);
      b.offset = p + 3;
      b.size = static_cast<uint32_t>(size - static_cast<uint64_t>(len) - 3);
      r_.blocks_[i].push_back(b);
      return;
    }
  }

  MkvReader &r_;
  std::string cache_;
  uint64_t cache_at_ = UINT64_MAX;
};

MkvReader::MkvReader(const std::string &path) : path_(path) {
  errno = 0;
  f_ = u8::fopen(path, "rb");  // _wfopen sets errno as fopen does
  // No such file: not_found, the code the reference's error_code gives its FileNotFoundError.
  if (f_ == nullptr && errno == ENOENT)
    throw DepzError(DEPZ_E_NOT_FOUND, path + ": no such file", "{\"path\": " + json_string(path) + "}");
  if (f_ == nullptr) io_error(path, "cannot open the file");
  if (depz::file64::seek(f_, 0, SEEK_END) != 0) io_error(path, "cannot seek");
  const int64_t n = depz::file64::tell(f_);
  if (n < 0) io_error(path, "cannot tell its size");
  size_ = static_cast<uint64_t>(n);
  try {
    Parse(*this).run();
  } catch (...) {
    std::fclose(f_);
    f_ = nullptr;
    throw;
  }
}

MkvReader::~MkvReader() {
  if (f_) std::fclose(f_);
}

std::optional<size_t> MkvReader::video_track() const noexcept {
  for (size_t i = 0; i < tracks_.size(); i++)
    if (tracks_[i].kind == TrackKind::video) return i;
  return std::nullopt;
}

std::string MkvReader::read(const MkvBlock &b) const {
  std::string out(b.size, '\0');
  if (b.size == 0) return out;
  if (depz::file64::seek(f_, static_cast<int64_t>(b.offset), SEEK_SET) != 0 || std::fread(out.data(), 1, b.size, f_) != b.size)
    io_error(path_, "cannot read a block");
  return out;
}

// ---- writing ----------------------------------------------------------------------

namespace {

std::string id_bytes(uint32_t id) {
  std::string s;
  if (id > 0xFFFFFF) s += static_cast<char>(id >> 24);
  if (id > 0xFFFF) s += static_cast<char>((id >> 16) & 0xFF);
  if (id > 0xFF) s += static_cast<char>((id >> 8) & 0xFF);
  s += static_cast<char>(id & 0xFF);
  return s;
}

// A size as an EBML VINT of `len` bytes (0: the shortest).
std::string size_bytes(uint64_t size, int len = 0) {
  if (len == 0) {
    len = 1;
    while (len < 8 && size >= (1ull << (7 * len)) - 1) len++;
  }
  std::string s(static_cast<size_t>(len), '\0');
  uint64_t v = size | (1ull << (7 * len));
  for (int k = len - 1; k >= 0; k--) {
    s[static_cast<size_t>(k)] = static_cast<char>(v & 0xFF);
    v >>= 8;
  }
  return s;
}

std::string element(uint32_t id, const std::string &data) { return id_bytes(id) + size_bytes(data.size()) + data; }

std::string uint_bytes(uint64_t v, int len = 0) {
  if (len == 0) {
    len = 1;
    while (len < 8 && (v >> (8 * len)) != 0) len++;
  }
  std::string s(static_cast<size_t>(len), '\0');
  for (int k = len - 1; k >= 0; k--) {
    s[static_cast<size_t>(k)] = static_cast<char>(v & 0xFF);
    v >>= 8;
  }
  return s;
}

std::string uint_element(uint32_t id, uint64_t v, int len = 0) { return element(id, uint_bytes(v, len)); }

std::string float_element(uint32_t id, double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  return element(id, uint_bytes(u, 8));
}

// A Void element of exactly n bytes (n ≥ 2).
std::string void_element(uint64_t n) {
  if (n < 9) return id_bytes(kVoid) + size_bytes(n - 2, 1) + std::string(n - 2, '\0');
  return id_bytes(kVoid) + size_bytes(n - 9, 8) + std::string(n - 9, '\0');
}

constexpr uint64_t kClusterBytes = 2 * 1024 * 1024;  // libavformat's cluster_size_limit of the reference
constexpr int64_t kClusterMs = 1000;                  // and cluster_time_limit
constexpr uint64_t kSeekHeadBytes = 160;              // the SeekHead reserved after the segment's start

}  // namespace

MkvWriter::MkvWriter(const std::string &path, MkvVideo video, std::vector<std::string> subtitle_titles,
                     std::string writing_app)
    : path_(path), video_(std::move(video)), titles_(std::move(subtitle_titles)), writing_app_(std::move(writing_app)) {
  f_ = u8::fopen(path, "w+b");
  if (f_ == nullptr) {
    const int err = errno;
    throw DepzError(DEPZ_E_IO_ERROR, "cannot create the recording " + path + ": " + std::strerror(err),
                    "{\"path\": " + json_string(path) + ", \"errno\": " + std::to_string(err) + "}");
  }
  // No buffer (the writer hands over whole clusters): a write that fails has failed here, and
  // nothing of it waits to come out before the next one.
  std::setvbuf(f_, nullptr, _IONBF, 0);
  std::random_device rd;
  std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ rd());
  for (int k = 0; k < 24; k++) {
    uint64_t u = 0;
    while (u == 0) u = gen() >> 8;  // 56 bits: 7-byte uids
    uids_.push_back(u);
  }
}

MkvWriter::~MkvWriter() {
  if (f_) {
    try {
      if (!closed_) close();
    } catch (...) {
    }
    if (f_) std::fclose(f_);
  }
}

void MkvWriter::set_tag(const std::string &name, const std::string &value) {
  for (auto &kv : tags_) {
    if (kv.first == name) {
      kv.second = value;
      return;
    }
  }
  tags_.emplace_back(name, value);
}

void MkvWriter::add_attachment(const std::string &name, const std::string &mimetype, const std::string &data) {
  MkvAttachment a{name, mimetype, data};
  attachments_.emplace_back(uint_bytes(uids_[16 + attachments_.size() % 8], 8), std::move(a));
}

void MkvWriter::out(const std::string &bytes) {
  if (seek_back_) {
    if (depz::file64::seek(f_, static_cast<int64_t>(pos_), SEEK_SET) != 0) io_error(path_, "cannot write after a failed write");
    seek_back_ = false;
  }
  if (!bytes.empty() && std::fwrite(bytes.data(), 1, bytes.size(), f_) != bytes.size()) {
    const int err = errno;
    std::clearerr(f_);
    seek_back_ = true;
    io_error(path_, std::string("cannot write: ") + std::strerror(err));
  }
  pos_ += bytes.size();
}

void MkvWriter::write_header() {
  if (pos_ != 0) {  // a header that failed part way: from the start of the file again
    pos_ = 0;
    seek_back_ = true;
  }
  out(element(kEbml, uint_element(kEbmlVersion, 1) + uint_element(kEbmlReadVersion, 1) +
                         uint_element(kEbmlMaxIdLength, 4) + uint_element(kEbmlMaxSizeLength, 8) +
                         element(kDocType, "matroska") + uint_element(kDocTypeVersion, 4) +
                         uint_element(kDocTypeReadVersion, 2)));
  // the segment: size unknown until close (a file cut off still reads)
  out(id_bytes(kSegment) + size_bytes(0x00FFFFFFFFFFFFFFull, 8));
  segment_data_ = pos_;
  seekhead_at_ = pos_;
  out(void_element(kSeekHeadBytes));
  // Info: 1 ms per tick, the duration patched at close
  info_at_ = pos_;
  std::string uuid;
  for (int k = 0; k < 2; k++) uuid += uint_bytes(uids_[static_cast<size_t>(10 + k)], 8);
  const std::string before_duration = uint_element(kTimestampScale, 1000000) + element(kMuxingApp, writing_app_) +
                                      element(kWritingApp, writing_app_) + element(kSegmentUuid, uuid);
  const std::string info_data = before_duration + float_element(kDuration, 0.0);
  const std::string info_head = id_bytes(kInfo) + size_bytes(info_data.size());
  duration_at_ = pos_ + info_head.size() + before_duration.size() + 3;  // id (2) + size (1)
  out(info_head + info_data);
  // Tracks: the video, then the subtitle tracks in order
  tracks_at_ = pos_;
  std::string tracks;
  {
    std::string v = uint_element(kTrackNumber, 1) + uint_element(kTrackUid, uids_[0]) + uint_element(kFlagLacing, 0) +
                    element(kLanguage, "und") + element(kCodecId, video_.codec_id) + uint_element(kTrackType, 1);
    std::string vid = uint_element(kPixelWidth, static_cast<uint64_t>(video_.width)) +
                      uint_element(kPixelHeight, static_cast<uint64_t>(video_.height));
    if (!video_.fourcc.empty()) vid += element(kColourSpace, video_.fourcc);
    v += element(kVideo, vid);
    tracks += element(kTrackEntry, v);
  }
  for (size_t i = 0; i < titles_.size(); i++) {
    std::string s = uint_element(kTrackNumber, i + 2) + uint_element(kTrackUid, uids_[1 + i % 9]) +
                    uint_element(kFlagLacing, 0) + uint_element(kFlagDefault, 0) + element(kName, titles_[i]) +
                    element(kLanguage, "und") + element(kCodecId, "S_TEXT/UTF8") + uint_element(kTrackType, 0x11);
    tracks += element(kTrackEntry, s);
  }
  out(element(kTracks, tracks));
  // Tags: the global ones (no target)
  tags_at_ = pos_;
  std::string tags;
  for (const auto &kv : tags_) {
    std::string simple = element(kTagName, kv.first) + element(kTagLanguage, "und") + element(kTagString, kv.second);
    tags += element(kTag, element(kTargets, "") + element(kSimpleTag, simple));
  }
  out(element(kTags, tags));
  attachments_at_ = pos_;
  if (!attachments_.empty()) {
    std::string files;
    for (const auto &[uid, a] : attachments_)
      files += element(kAttachedFile, element(kFileName, a.name) + element(kFileMediaType, a.mimetype) +
                                          element(kFileData, a.data) + element(kFileUid, uid));
    out(element(kAttachments, files));
  }
  clusters_at_ = pos_;
  header_ = true;
}

static int64_t to_ms(int64_t us) {  // libavformat's av_rescale_q: halves away from zero
  return us >= 0 ? (us + 500) / 1000 : -((-us + 500) / 1000);
}

void MkvWriter::block(uint64_t track_number, int64_t time_ms, const std::string &payload, bool simple,
                      int64_t duration_ms) {
  if (closed_) throw DepzError(DEPZ_E_INVALID_STATE, "the recording is closed");
  if (!header_) write_header();
  const bool video = track_number == 1;
  if (cluster_time_ >= 0 &&
      ((video && (cluster_.size() + payload.size() > kClusterBytes || time_ms - cluster_time_ >= kClusterMs)) ||
       time_ms - cluster_time_ > 32767 || time_ms - cluster_time_ < -32768))
    flush_cluster();
  if (cluster_time_ < 0) {
    cluster_time_ = std::max<int64_t>(0, time_ms);
    cluster_ = uint_element(kTimestamp, static_cast<uint64_t>(cluster_time_));
  }
  const int16_t rel = static_cast<int16_t>(time_ms - cluster_time_);
  std::string head = size_bytes(track_number);  // a track number is a VINT
  head += static_cast<char>((static_cast<uint16_t>(rel) >> 8) & 0xFF);
  head += static_cast<char>(static_cast<uint16_t>(rel) & 0xFF);
  head += static_cast<char>(simple ? 0x80 : 0x00);  // a key frame; no lacing
  if (video && !cue_pending_) {
    cue_pending_ = true;
    cue_time_ = time_ms;
    cue_relative_ = cluster_.size();
  }
  if (simple) {
    cluster_ += element(kSimpleBlock, head + payload);
  } else {
    cluster_ += element(kBlockGroup, element(kBlock, head + payload) +
                                         uint_element(kBlockDuration, static_cast<uint64_t>(duration_ms)));
  }
  duration_ms_ = std::max(duration_ms_, time_ms + duration_ms);
}

void MkvWriter::flush_cluster() {
  if (cluster_time_ < 0) return;
  const uint64_t at = pos_ - segment_data_;
  out(id_bytes(kCluster) + size_bytes(cluster_.size(), 8) + cluster_);  // a failed write keeps the cluster
  if (cue_pending_) cues_.push_back({cue_time_, at, cue_relative_});
  cue_pending_ = false;
  cluster_.clear();
  cluster_time_ = -1;
  // Through to the system at once (the reference's flush_packets): a process killed
  // without close() leaves a file that reads up to about its last second.
  if (std::fflush(f_) != 0) {
    const int err = errno;
    std::clearerr(f_);
    io_error(path_, std::string("cannot write: ") + std::strerror(err));
  }
}

void MkvWriter::write_video(int64_t time_us, const std::string &payload) {
  block(1, to_ms(time_us), payload, true, 0);
}

void MkvWriter::write_subtitle(size_t track, int64_t time_us, const std::string &payload) {
  if (track >= titles_.size()) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such subtitle track");
  block(track + 2, to_ms(time_us), payload, false, 1);
}

void MkvWriter::close() {
  if (closed_) return;
  if (!header_) write_header();
  flush_cluster();
  closed_ = true;
  // The cues, moved to the front (after the attachments): the clusters shift by their size.
  auto cues_of = [&](uint64_t shift) {
    std::string points;
    for (const Cue &c : cues_) {
      std::string pos = uint_element(kCueTrack, 1) + uint_element(kCueClusterPosition, c.cluster + shift, 8) +
                        uint_element(kCueRelativePosition, c.relative, 8);
      points += element(kCuePoint, uint_element(kCueTime, static_cast<uint64_t>(c.time_ms), 8) +
                                       element(kCueTrackPositions, pos));
    }
    return element(kCues, points);
  };
  const std::string cues = cues_.empty() ? std::string() : cues_of(0);
  const uint64_t shift = cues.size();  // fixed-size numbers: the size does not depend on the shift
  const std::string cues_final = cues_.empty() ? std::string() : cues_of(shift);
  if (shift > 0) {
    // move [clusters_at_, pos_) up by shift, from the end
    std::vector<char> buf(1 << 20);
    uint64_t end = pos_;
    while (end > clusters_at_) {
      const uint64_t n = std::min<uint64_t>(buf.size(), end - clusters_at_);
      const uint64_t from = end - n;
      if (depz::file64::seek(f_, static_cast<int64_t>(from), SEEK_SET) != 0 || std::fread(buf.data(), 1, n, f_) != n)
        io_error(path_, "cannot read back to move the cues");
      if (depz::file64::seek(f_, static_cast<int64_t>(from + shift), SEEK_SET) != 0 || std::fwrite(buf.data(), 1, n, f_) != n)
        io_error(path_, "cannot write (disk full?)");
      end = from;
    }
    if (depz::file64::seek(f_, static_cast<int64_t>(clusters_at_), SEEK_SET) != 0 ||
        std::fwrite(cues_final.data(), 1, cues_final.size(), f_) != cues_final.size())
      io_error(path_, "cannot write the cues");
    pos_ += shift;
  }
  auto patch = [&](uint64_t at, const std::string &bytes) {
    if (depz::file64::seek(f_, static_cast<int64_t>(at), SEEK_SET) != 0 || std::fwrite(bytes.data(), 1, bytes.size(), f_) != bytes.size())
      io_error(path_, "cannot write the header");
  };
  // the duration (ms, as a float of TimestampScale ticks)
  {
    double d = static_cast<double>(duration_ms_);
    uint64_t u;
    std::memcpy(&u, &d, 8);
    patch(duration_at_, uint_bytes(u, 8));
  }
  // the SeekHead, in the space reserved for it
  {
    auto seek = [&](uint32_t id, uint64_t at) {
      return element(kSeek, element(kSeekId, id_bytes(id)) + uint_element(kSeekPosition, at - segment_data_, 8));
    };
    std::string entries = seek(kInfo, info_at_) + seek(kTracks, tracks_at_) + seek(kTags, tags_at_);
    if (!attachments_.empty()) entries += seek(kAttachments, attachments_at_);
    if (shift > 0) entries += seek(kCues, clusters_at_);
    std::string head = element(kSeekHead, entries);
    head += void_element(kSeekHeadBytes - head.size());
    patch(seekhead_at_, head);
  }
  // the segment's size
  patch(segment_data_ - 8, size_bytes(pos_ - segment_data_, 8));
  if (std::fflush(f_) != 0) io_error(path_, "cannot write (disk full?)");
  std::fclose(f_);
  f_ = nullptr;
}

}  // namespace depz::recording
