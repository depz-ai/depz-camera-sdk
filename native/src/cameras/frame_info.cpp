// SPDX-License-Identifier: Apache-2.0
#include "cameras/frame_info.hpp"

#include <algorithm>
#include <stdexcept>

#include "common/pynum.hpp"

namespace depz::cameras::frame_info {

namespace {
constexpr size_t kPendingMax = 64;
}

bool allowed(int32_t addr) noexcept { return addr == kHead || (addr >= kRing && addr < kRing + kSlots * kEntry); }

std::array<uint8_t, kEntry> entry_bytes(const FrameRecord &rec) noexcept {
  std::array<uint8_t, kEntry> b{};
  const int64_t c = rec.counter & 0xFFFF, t = rec.tick & 0xFFFFFF, e = rec.exposure_lines & 0xFFFF,
                l = rec.frame_length_lines & 0xFFFF;
  b[0] = static_cast<uint8_t>(c >> 8);
  b[1] = static_cast<uint8_t>(c);
  b[2] = static_cast<uint8_t>(t >> 16);
  b[3] = static_cast<uint8_t>(t >> 8);
  b[4] = static_cast<uint8_t>(t);
  b[5] = static_cast<uint8_t>(e >> 8);
  b[6] = static_cast<uint8_t>(e);
  b[7] = static_cast<uint8_t>(l >> 8);
  b[8] = static_cast<uint8_t>(l);
  int32_t sum = kCheckSeed;
  for (int i = 0; i < 9; i++) sum += b[static_cast<size_t>(i)];
  b[9] = static_cast<uint8_t>(sum & 0xFF);
  return b;
}

std::optional<FrameRecord> parse_entry(const uint8_t *d, size_t n) noexcept {
  if (n != kEntry) return std::nullopt;
  int32_t sum = kCheckSeed;
  for (int i = 0; i < 9; i++) sum += d[i];
  if ((sum & 0xFF) != d[9]) return std::nullopt;
  FrameRecord r;
  r.counter = (int64_t{d[0]} << 8) | d[1];
  r.tick = (int64_t{d[2]} << 16) | (int64_t{d[3]} << 8) | d[4];
  r.exposure_lines = (int64_t{d[5]} << 8) | d[6];
  r.frame_length_lines = (int64_t{d[7]} << 8) | d[8];
  return r;
}

// ---- the reader ---------------------------------------------------------------------

FrameRingReader::FrameRingReader(ReadByte read_byte, Guard guard, std::function<int64_t()> clock)
    : read_(std::move(read_byte)), guard_(std::move(guard)), clock_(std::move(clock)) {}

void FrameRingReader::seed(int64_t head, int64_t counter) {
  last_ = py::mod(head, kSlots);
  counter_ = counter;
}

int32_t FrameRingReader::byte(int32_t addr) {
  if (!allowed(addr)) throw std::invalid_argument("XDATA address is not the frame ring");
  return read_(addr);
}

int64_t FrameRingReader::head() {
  const int64_t a = clock_ ? clock_() : 0;
  int32_t h = 0;
  {
    std::function<void()> release = guard_ ? guard_() : std::function<void()>{};
    try {
      h = byte(kHead);
    } catch (...) {
      if (release) release();
      throw;
    }
    if (release) release();
  }
  if (clock_) head_read_ns = std::make_pair(a, clock_());
  return py::mod(h, kSlots);
}

std::optional<FrameRecord> FrameRingReader::entry(int64_t slot) {
  const int32_t at = kRing + static_cast<int32_t>(slot) * kEntry;
  for (int attempt = 0; attempt < 2; attempt++) {  // once more when torn by the firmware's write
    std::array<uint8_t, kEntry> buf{};
    std::function<void()> release = guard_ ? guard_() : std::function<void()>{};
    try {
      for (int32_t i = 0; i < kEntry; i++) buf[static_cast<size_t>(i)] = static_cast<uint8_t>(byte(at + i));
    } catch (...) {
      if (release) release();
      throw;
    }
    if (release) release();
    if (auto rec = parse_entry(buf.data(), buf.size())) return rec;
  }
  return std::nullopt;
}

int64_t FrameRingReader::ahead(const FrameRecord &rec) const {
  const int64_t d = py::mod(rec.counter - *counter_, int64_t{1} << 16);
  return d >= (int64_t{1} << 15) ? 0 : d;
}

std::vector<std::pair<int64_t, FrameRecord>> FrameRingReader::poll_newest() {
  const int64_t h = head();
  last_ = h;
  newest.reset();
  const auto rec = entry(py::mod(h - 1, kSlots));
  if (!rec) return {};
  int64_t c;
  if (!counter_) {
    c = rec->counter;
  } else {
    const int64_t d = ahead(*rec);
    if (d == 0) {
      if (rec->counter == (*counter_ & 0xFFFF)) newest = counter_;
      return {};
    }
    c = *counter_ + d;
  }
  counter_ = c;
  newest = c;
  return {{c, *rec}};
}

std::vector<FrameRecord> FrameRingReader::poll() {
  std::vector<FrameRecord> out;
  for (auto &[c, rec] : poll_counted()) out.push_back(rec);
  return out;
}

std::pair<std::vector<FrameRecord>, std::optional<FrameRecord>> FrameRingReader::read_slots(int64_t h, int64_t n) {
  std::vector<FrameRecord> out;
  std::optional<FrameRecord> top;
  for (int64_t k = n; k > 0; k--) {
    if (auto rec = entry(py::mod(h - k, kSlots))) {
      out.push_back(*rec);
      if (k == 1) top = rec;
    }
  }
  return {out, top};
}

std::vector<std::pair<int64_t, FrameRecord>> FrameRingReader::poll_counted() {
  const int64_t h = head();
  newest.reset();
  const int64_t n = last_ ? py::mod(h - *last_, kSlots) : kSlots - 1;
  last_ = h;
  auto [recs, top] = read_slots(h, n);
  if (counter_) {
    bool lapped;
    if (n == 0) {  // nothing new - or exactly one lap: the newest says
      top = entry(py::mod(h - 1, kSlots));
      lapped = top && ahead(*top) > 0;
    } else {  // the oldest new one is further on than n frames
      lapped = !recs.empty() && ahead(recs.front()) > n;
    }
    if (lapped) std::tie(recs, top) = read_slots(h, kSlots - 1);
  }
  std::vector<std::pair<int64_t, FrameRecord>> out;
  for (const FrameRecord &rec : recs) {
    int64_t c;
    if (!counter_) {
      c = rec.counter;
    } else {
      const int64_t d = ahead(rec);
      if (d == 0) continue;  // returned before
      lost += d - 1;
      c = *counter_ + d;
    }
    counter_ = c;
    out.emplace_back(c, rec);
  }
  if (top && counter_ && top->counter == (*counter_ & 0xFFFF)) newest = counter_;
  return out;
}

std::optional<std::pair<int64_t, int64_t>> FrameRingReader::probe() {
  const int64_t h = head();
  if (h < 0 || h >= kSlots) return std::nullopt;
  const auto newest_rec = entry(py::mod(h - 1, kSlots));
  const auto before = entry(py::mod(h - 2, kSlots));
  if (!newest_rec || !before || py::mod(newest_rec->counter - before->counter, int64_t{1} << 16) != 1)
    return std::nullopt;
  return std::make_pair(h, newest_rec->counter);
}

// ---- pairing --------------------------------------------------------------------------

CounterPairing::CounterPairing(int64_t before_ns, int64_t after_ns, int64_t agree, int64_t lag, size_t keep_frames,
                               int64_t max_wait_ns)
    : before_ns_(before_ns),
      after_ns_(after_ns),
      lag_(lag),
      agree_(std::max<int64_t>(1, agree)),
      max_wait_ns_(max_wait_ns),
      keep_(keep_frames) {}

void CounterPairing::note_frame(int64_t frame, int64_t t_ns) {
  if (frames_.count(frame)) return;
  frames_[frame] = t_ns;
  order_.push_back(frame);
  while (order_.size() > keep_) {
    frames_.erase(order_.front());
    order_.pop_front();
  }
}

void CounterPairing::note_sample(int64_t a_ns, int64_t b_ns, int64_t counter) {
  pending_.push_back({a_ns, b_ns, counter});
  while (pending_.size() > kPendingMax) pending_.pop_front();
}

std::variant<int64_t, std::monostate, bool> CounterPairing::place(int64_t a, int64_t b) const {
  if (frames_.empty()) return false;
  int64_t latest = frames_.begin()->second;
  for (const auto &[f, t] : frames_) latest = std::max(latest, t);
  if (latest - before_ns_ <= b) return false;  // a frame whose window may hold b is still to come
  std::optional<int64_t> best;
  for (const auto &[f, t] : frames_) {
    if (t - before_ns_ <= b && t + after_ns_ >= a) return std::monostate{};  // the read touches a window
    if (t + after_ns_ < a && (!best || f > *best)) best = f;
  }
  if (!best || !frames_.count(*best + 1)) return std::monostate{};
  return *best - lag_;
}

const char *CounterPairing::resolve(int64_t now_ns) {
  const char *event = "";
  std::deque<Pending> keep;
  while (!pending_.empty()) {
    const Pending s = pending_.front();
    pending_.pop_front();
    const auto f = place(s.a, s.b);
    if (std::holds_alternative<bool>(f)) {
      if (now_ns - s.b < max_wait_ns_) {
        keep.push_back(s);
        while (keep.size() > kPendingMax) keep.pop_front();
      }
      continue;
    }
    if (std::holds_alternative<std::monostate>(f)) continue;
    samples_used += 1;
    const int64_t cand = s.c - std::get<int64_t>(f);
    if (offset && cand == *offset) {
      run_.clear();
      continue;
    }
    if (!run_.empty() && run_.back() != cand) run_.clear();
    run_.push_back(cand);
    if (static_cast<int64_t>(run_.size()) >= agree_) {
      event = offset ? "slipped" : "anchored";
      if (offset) slips += 1;
      offset = cand;
      run_.clear();
    }
  }
  pending_ = std::move(keep);
  return event;
}

}  // namespace depz::cameras::frame_info
