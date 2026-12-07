// SPDX-License-Identifier: Apache-2.0
#include "timing/clock_sync.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "common/pynum.hpp"

namespace depz::timing {

namespace {
constexpr int64_t kU32 = int64_t{1} << 32;
constexpr int64_t kNs = 1000000000;
}  // namespace

ClockSync::ClockSync(int64_t clock_hz, const ClockSyncParams &params) : clock_hz_(clock_hz), p_(params) {
  if (clock_hz <= 0) throw std::invalid_argument("clock_hz must be positive");
  p_.restart_after_samples = std::max<int64_t>(1, p_.restart_after_samples);
  reset();
}

void ClockSync::reset() {
  has_origin_ = false;
  origin_ticks_ = origin_host_ = 0;
  last_ticks_ = last_host_ = 0;
  buckets_.clear();
  a_ = 0.0;
  b_ = 1.0;
  residual_ns_ = trend_ns_ = early_ns_ = 0.0;
  late_run_ = 0;
}

void ClockSync::add(int64_t ticks, int64_t host_ns) {
  ticks = py::mod(ticks, kU32);
  dropped = false;
  if (!has_origin_) {
    has_origin_ = true;
    origin_ticks_ = last_ticks_ = ticks;
    origin_host_ = last_host_ = host_ns;
    take(ticks, host_ns);
    return;
  }
  if (host_ns < last_host_) {
    restart(ticks, host_ns);
    return;
  }
  const int64_t full = unwrap(ticks, last_ticks_, host_ns - last_host_);
  const double x = x_of(full);
  const double off = static_cast<double>(host_ns - origin_host_) - line(x);
  if (!buckets_.empty() && off < -static_cast<double>(p_.max_jump_ns)) {
    restart(ticks, host_ns);
    return;
  }
  if (!buckets_.empty() && off > static_cast<double>(p_.max_jump_ns)) {
    late_run_ += 1;
    if (late_run_ >= p_.restart_after_samples)
      restart(ticks, host_ns);
    else
      dropped = true;
    return;
  }
  late_run_ = 0;
  last_ticks_ = full;
  last_host_ = host_ns;
  if (!buckets_.empty() && buckets_.back().k != py::floordiv(host_ns - origin_host_, p_.bucket_ns))
    early_ns_ = 0.0;  // a new bucket
  take(full, host_ns);
  // a sample earlier than the line: the line is off by at least that much
  const double early = -(static_cast<double>(host_ns - origin_host_) - line(x));
  if (early > early_ns_) early_ns_ = early;
}

void ClockSync::restart(int64_t ticks, int64_t host_ns) {
  restarts += 1;
  reset();
  add(ticks, host_ns);
}

int64_t ClockSync::unwrap(int64_t ticks, int64_t near_ticks, int64_t elapsed_ns) const {
  const int64_t expected =
      near_ticks + static_cast<int64_t>(py::floordiv(static_cast<py::i128>(elapsed_ns) * clock_hz_, py::i128{kNs}));
  const int64_t base = expected - py::mod(expected, kU32);
  const int64_t cands[3] = {base - kU32 + ticks, base + ticks, base + kU32 + ticks};
  int64_t best = cands[0];
  for (int i = 1; i < 3; i++) {
    const auto d = [&](int64_t c) { return c > expected ? c - expected : expected - c; };
    if (d(cands[i]) < d(best)) best = cands[i];
  }
  return best;
}

double ClockSync::x_of(int64_t full_ticks) const {
  return py::true_div(static_cast<py::i128>(full_ticks - origin_ticks_) * kNs, clock_hz_);
}

void ClockSync::take(int64_t full, int64_t host_ns) {
  const double x = x_of(full);
  const int64_t y = host_ns - origin_host_;
  const int64_t k = py::floordiv(y, p_.bucket_ns);
  if (!buckets_.empty() && buckets_.back().k == k) {
    Bucket &last = buckets_.back();
    if (static_cast<double>(y) - x < static_cast<double>(last.y) - last.x) {
      last.x = x;
      last.y = y;
      if (static_cast<int64_t>(buckets_.size()) > p_.min_buckets) return;  // the fit takes completed buckets only
    } else {
      return;
    }
  } else {
    buckets_.push_back({k, x, y});
    const auto keep = static_cast<size_t>(std::max<int64_t>(0, p_.window_buckets));
    if (buckets_.size() > keep) buckets_.erase(buckets_.begin(), buckets_.end() - static_cast<ptrdiff_t>(keep));
  }
  fit();
}

void ClockSync::fit() {
  size_t n = buckets_.size();
  if (static_cast<int64_t>(n) > p_.min_buckets) n -= 1;  // the completed buckets
  if (n < 2) {
    const Bucket &b = buckets_.front();
    a_ = static_cast<double>(b.y) - b.x;
    b_ = 1.0;
    residual_ns_ = trend_ns_ = 0.0;
    return;
  }
  // host - device against device, centred
  const double dn = static_cast<double>(n);
  double sx = 0.0, sd = 0.0;
  for (size_t i = 0; i < n; i++) sx += buckets_[i].x;
  for (size_t i = 0; i < n; i++) sd += static_cast<double>(buckets_[i].y) - buckets_[i].x;
  const double mx = sx / dn;
  const double my = sd / dn;
  double sxx = 0.0, sxy = 0.0;
  for (size_t i = 0; i < n; i++) {
    const double d = buckets_[i].x - mx;
    sxx += d * d;
  }
  for (size_t i = 0; i < n; i++)
    sxy += (buckets_[i].x - mx) * (static_cast<double>(buckets_[i].y) - buckets_[i].x - my);
  const double slope = sxx > 0 ? sxy / sxx : 0.0;
  b_ = 1.0 + slope;
  a_ = my - slope * mx;
  double ss = 0.0, r_last = 0.0, r_prev = 0.0;
  for (size_t i = 0; i < n; i++) {
    const double r = static_cast<double>(buckets_[i].y) - line(buckets_[i].x);
    ss += r * r;
    r_prev = r_last;
    r_last = r;
  }
  residual_ns_ = std::sqrt(ss / dn);
  // the line lags a drift change: the newest residual carried on by its trend
  trend_ns_ = 1.5 * std::fabs(r_last) + 2.0 * std::fabs(r_last - r_prev);
}

int64_t ClockSync::uncertainty_ns() const noexcept {
  if (static_cast<int64_t>(buckets_.size()) <= p_.min_buckets) return p_.unsettled_uncertainty_ns;
  return std::max({p_.residual_floor_ns, py::round_int(residual_ns_), py::round_int(trend_ns_),
                   py::round_int(early_ns_)});
}

std::optional<int64_t> ClockSync::to_host_ns(int64_t ticks) const {
  if (!has_origin_) return std::nullopt;
  const int64_t full = unwrap(py::mod(ticks, kU32), last_ticks_, 0);
  return origin_host_ + py::round_int(line(x_of(full)));
}

int64_t ClockSync::ticks_to_ns(int64_t ticks) const {
  return py::round_int(py::true_div(static_cast<py::i128>(ticks) * kNs, clock_hz_) * b_);
}

}  // namespace depz::timing
