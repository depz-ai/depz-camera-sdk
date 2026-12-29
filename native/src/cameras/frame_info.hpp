// SPDX-License-Identifier: Apache-2.0
//
// The per-frame records of a DEPZ Odin with the firmware feature "frame-info"
// (contracts/frame-info): the ring's entries, a reader of the ring (read only:
// the head and the ring, nothing else) and the pairing of the camera's frame
// counter with the stream's frames. Python: depz_camera_sdk.cameras.frame_info
// (parse_entry, entry_bytes, FrameRingReader, probe, CounterPairing). The
// source's polling thread: sources/frame_records.cpp; the extension-unit access: the closed
// part's.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace depz::cameras::frame_info {

inline constexpr int32_t kHead = 0x0FC6;
inline constexpr int32_t kRing = 0x1640;
inline constexpr int32_t kSlots = 64;
inline constexpr int32_t kEntry = 10;
inline constexpr int32_t kCheckSeed = 0x5A;

// Whether an XDATA address is one the reader may ask for (the head, the ring).
bool allowed(int32_t addr) noexcept;

struct FrameRecord {
  int64_t counter = 0;             // low 16 bits of the frame counter
  int64_t tick = 0;                // low 24 bits of the firmware's millisecond count
  int64_t exposure_lines = 0;      // the exposure of this frame, sensor lines
  int64_t frame_length_lines = 0;  // the frame length (VTS) of this frame
  bool operator==(const FrameRecord &) const = default;
};

std::array<uint8_t, kEntry> entry_bytes(const FrameRecord &rec) noexcept;
// The record of one entry, or none (a wrong check: never written, or torn).
std::optional<FrameRecord> parse_entry(const uint8_t *data, size_t n) noexcept;

// Reads the entries written since the last poll. read_byte(addr) reads one XDATA
// byte (it may throw: a failed read); only the head and the ring are asked for
// (std::invalid_argument otherwise). guard(): held around one head read / one
// entry read; clock(): the host clock of head_read_ns.
class FrameRingReader {
 public:
  using ReadByte = std::function<int32_t(int32_t)>;
  using Guard = std::function<std::function<void()>()>;  // takes the lock, returns its release
  explicit FrameRingReader(ReadByte read_byte, Guard guard = {}, std::function<int64_t()> clock = {});

  void seed(int64_t head, int64_t counter);
  std::vector<std::pair<int64_t, FrameRecord>> poll_newest();
  std::vector<FrameRecord> poll();
  std::vector<std::pair<int64_t, FrameRecord>> poll_counted();

  int64_t lost = 0;
  std::optional<std::pair<int64_t, int64_t>> head_read_ns;
  std::optional<int64_t> newest;

  // (head, counter of the newest entry) when the camera keeps the ring, else none.
  std::optional<std::pair<int64_t, int64_t>> probe();

 private:
  int64_t head();
  int32_t byte(int32_t addr);
  std::optional<FrameRecord> entry(int64_t slot);
  int64_t ahead(const FrameRecord &rec) const;
  std::pair<std::vector<FrameRecord>, std::optional<FrameRecord>> read_slots(int64_t head, int64_t n);

  ReadByte read_;
  Guard guard_;
  std::function<int64_t()> clock_;
  std::optional<int64_t> last_;
  std::optional<int64_t> counter_;
};

// Pairs the camera's frame counter with the stream's frames by time
// (contracts/frame-info/README.md "Pairing"): frame = counter - offset.
class CounterPairing {
 public:
  CounterPairing(int64_t before_ns, int64_t after_ns, int64_t agree = 3, int64_t lag = 0, size_t keep_frames = 256,
                 int64_t max_wait_ns = 3000000000);
  void note_frame(int64_t frame, int64_t t_ns);
  void note_sample(int64_t a_ns, int64_t b_ns, int64_t counter);
  // "anchored" when the offset was taken for the first time, "slipped" when it changed, else "".
  const char *resolve(int64_t now_ns);

  std::optional<int64_t> offset;
  int64_t slips = 0;
  int64_t samples_used = 0;

 private:
  struct Pending {
    int64_t a, b, c;
  };
  // the frame the newest entry at a head read in [a, b] belongs to (int64_t); monostate: says
  // nothing; bool: not yet
  std::variant<int64_t, std::monostate, bool> place(int64_t a, int64_t b) const;

  int64_t before_ns_, after_ns_, lag_, agree_, max_wait_ns_;
  std::map<int64_t, int64_t> frames_;
  std::deque<int64_t> order_;
  size_t keep_;
  std::deque<Pending> pending_;
  std::vector<int64_t> run_;
};

}  // namespace depz::cameras::frame_info
