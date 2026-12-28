// SPDX-License-Identifier: Apache-2.0
//
// Matroska, as far as a DEPZ recording needs it (contracts/recording/FORMAT.md
// section 1): a reader of the container (global tags, tracks, attachments, every
// block's time and place) and a one-pass writer (one video track, subtitle tracks
// found by their title, one attachment, the global tags; cues moved to the front
// at the end, clusters of at most 2 MiB and 1 s; times in ms).
//
// The reference reads and writes with libavformat (PyAV). What a reader sees of a
// file - the tags, the streams' codec, title, time base and size, the attachments,
// each packet's time in ms and its bytes - is the same for both writers; the bytes
// of the files are not (libavformat writes a random segment UID and its own ENCODER
// tag, and lays the header out its own way).
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace depz::recording {

// ---- reading ----------------------------------------------------------------------

enum class TrackKind { video, subtitle, other };

struct MkvTrack {
  uint64_t number = 0;
  TrackKind kind = TrackKind::other;
  std::string codec_id;        // "V_MJPEG", "V_UNCOMPRESSED", "S_TEXT/UTF8", ...
  std::string codec;           // libavformat's name: "mjpeg", "rawvideo", "srt", ...
  std::string title;           // the track's Name ("" when none)
  std::string fourcc;          // a raw video's colour space or BITMAPINFOHEADER compression ("YUY2"), else ""
  int32_t width = 0, height = 0;
};

struct MkvAttachment {
  std::string name, mimetype;
  std::string data;
};

// One block of a track: its time in ms (the container's), where its bytes are.
struct MkvBlock {
  int64_t time_ms = 0;
  uint64_t offset = 0;  // in the file
  uint32_t size = 0;
};

class MkvReader {
 public:
  // Reads the header and indexes every block (one pass over the file).
  // Throws DepzError (io_error: not readable; recording_unsupported: not a Matroska file).
  explicit MkvReader(const std::string &path);
  ~MkvReader();
  MkvReader(const MkvReader &) = delete;
  MkvReader &operator=(const MkvReader &) = delete;

  const std::string &path() const noexcept { return path_; }
  // The global tags (a tag without a target), in file order of their names.
  const std::map<std::string, std::string> &tags() const noexcept { return tags_; }
  const std::vector<MkvTrack> &tracks() const noexcept { return tracks_; }
  const std::vector<MkvAttachment> &attachments() const noexcept { return attachments_; }
  // The blocks of a track (its index in tracks()), in file order.
  const std::vector<MkvBlock> &blocks(size_t track) const { return blocks_.at(track); }
  // Info's Duration in µs (none when the file does not say).
  std::optional<int64_t> duration_us() const noexcept { return duration_us_; }
  // The segment's header (what comes before its first cluster) is cut off by the end of the
  // file: an element of it, or its last element's head, runs past the end. libavformat
  // reads no container from such a file (the reference's recording_unsupported at open).
  bool header_cut() const noexcept { return header_cut_; }
  // The first video track's index in tracks(), none without one.
  std::optional<size_t> video_track() const noexcept;
  // A block's bytes.
  std::string read(const MkvBlock &b) const;

 private:
  std::string path_;
  std::FILE *f_ = nullptr;
  uint64_t size_ = 0;
  uint64_t timestamp_scale_ = 1000000;  // ns per tick
  std::optional<int64_t> duration_us_;
  bool header_cut_ = false;
  std::map<std::string, std::string> tags_;
  std::vector<MkvTrack> tracks_;
  std::vector<MkvAttachment> attachments_;
  std::vector<std::vector<MkvBlock>> blocks_;
  friend class Parse;
};

// ---- writing ----------------------------------------------------------------------

struct MkvVideo {
  std::string codec_id = "V_MJPEG";  // or "V_UNCOMPRESSED" (with fourcc "YUY2")
  std::string fourcc;                // V_UNCOMPRESSED: its colour space
  int32_t width = 0, height = 0;
};

class MkvWriter {
 public:
  // Creates the file (truncates). Throws DepzError io_error.
  MkvWriter(const std::string &path, MkvVideo video, std::vector<std::string> subtitle_titles,
            std::string writing_app);
  ~MkvWriter();
  MkvWriter(const MkvWriter &) = delete;
  MkvWriter &operator=(const MkvWriter &) = delete;

  void set_tag(const std::string &name, const std::string &value);
  void add_attachment(const std::string &name, const std::string &mimetype, const std::string &data);
  // The header (tags, tracks, attachments) is written with the first block.
  // A video frame (a key frame) at time us (≥ 0; stored in ms, rounded half away from zero).
  void write_video(int64_t time_us, const std::string &payload);
  // A packet of subtitle track `track` (an index of subtitle_titles), with a duration of 1 ms.
  void write_subtitle(size_t track, int64_t time_us, const std::string &payload);
  // Flushes the last cluster, moves the cues to the front, writes the duration and
  // the sizes. Throws DepzError io_error.
  void close();

 private:
  void write_header();
  void block(uint64_t track_number, int64_t time_ms, const std::string &payload, bool simple, int64_t duration_ms);
  void flush_cluster();
  void out(const std::string &bytes);

  std::string path_;
  std::FILE *f_ = nullptr;
  MkvVideo video_;
  std::vector<std::string> titles_;
  std::string writing_app_;
  std::vector<std::pair<std::string, std::string>> tags_;
  std::vector<std::pair<std::string, MkvAttachment>> attachments_;  // (uid bytes, file)
  bool header_ = false, closed_ = false;
  uint64_t segment_data_ = 0;    // file offset of the segment's data
  uint64_t seekhead_at_ = 0;     // file offset of the reserved SeekHead (a Void)
  uint64_t duration_at_ = 0;     // file offset of the Duration's float
  uint64_t info_at_ = 0, tracks_at_ = 0, attachments_at_ = 0, tags_at_ = 0, clusters_at_ = 0;
  uint64_t pos_ = 0;             // bytes written
  bool seek_back_ = false;       // a write failed part way: the next one starts at pos_ again
  // the cluster being filled
  std::string cluster_;
  int64_t cluster_time_ = -1;
  struct Cue {
    int64_t time_ms;
    uint64_t cluster;            // cluster offset relative to the segment's data
    uint64_t relative;           // the block's offset within the cluster's data
  };
  std::vector<Cue> cues_;
  bool cue_pending_ = false;
  int64_t cue_time_ = 0;
  uint64_t cue_relative_ = 0;
  int64_t duration_ms_ = 0;
  std::vector<uint64_t> uids_;
};

}  // namespace depz::recording
