// SPDX-License-Identifier: Apache-2.0
//
// Unit tests of the classical matchers and the disparity rules where the
// contract vectors (contracts/imaging/classical_depth.json) do not reach: the
// refusals, the reuse of a matcher across calls and control changes, strides,
// and the open tree's own check that a matcher finds a known shift (the
// vectors are not part of the open repository).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <vector>

#include "common/abi.hpp"
#include "depth/disparity_rules.hpp"
#include "inference/classical_stereo.hpp"

using namespace depz;
using classical::Kind;

namespace {

// A textured BGR pair, the right eye the left moved by shift columns (as a camera sees a far wall).
struct Pair {
  int32_t w, h;
  int64_t stride;
  std::vector<uint8_t> left, right;
};

uint8_t texture(int64_t x, int64_t y, int64_t c) {
  const uint64_t h = (static_cast<uint64_t>((x >> 1) * 73856093) ^ static_cast<uint64_t>((y >> 1) * 19349663) ^
                      static_cast<uint64_t>((c + 7) * 83492791)) &
                     0xFFFFFFFFu;
  return static_cast<uint8_t>((h >> 11) & 255);
}

Pair shifted(int32_t w, int32_t h, int32_t shift, int64_t pad = 0) {
  Pair p{w, h, 3 * static_cast<int64_t>(w) + pad, {}, {}};
  p.left.assign(static_cast<size_t>(p.stride * h), 0);
  p.right = p.left;
  for (int64_t y = 0; y < h; y++)
    for (int64_t x = 0; x < w; x++)
      for (int64_t c = 0; c < 3; c++) {
        p.left[static_cast<size_t>(y * p.stride + 3 * x + c)] = texture(x, y, c);
        p.right[static_cast<size_t>(y * p.stride + 3 * x + c)] = texture(x + shift, y, c);
      }
  return p;
}

classical::BgrView left_of(const Pair &p) { return {p.left.data(), p.w, p.h, p.stride}; }
classical::BgrView right_of(const Pair &p) { return {p.right.data(), p.w, p.h, p.stride}; }

std::vector<float> run(classical::Matcher &m, const Pair &p) {
  std::vector<float> out(static_cast<size_t>(p.w) * p.h);
  m.compute(left_of(p), right_of(p), {0, 0, p.w, p.h}, out.data(), static_cast<int64_t>(p.w) * 4);
  return out;
}

depz_status code_of(auto &&f) {
  try {
    f();
  } catch (const detail::DepzError &e) {
    return e.code();
  }
  return DEPZ_OK;
}

}  // namespace

TEST_CASE("each matcher finds a known shift") {
  for (Kind kind : {Kind::sgbm, Kind::stereo_bm}) {
    CAPTURE(classical::slug(kind));
    const Pair p = shifted(160, 48, 9, 7);
    classical::Matcher m(kind, p.h, p.w);
    m.control_set("num_disparities", 32);
    const std::vector<float> d = run(m, p);
    size_t right = 0, valid = 0;
    for (float v : d)
      if (v > depth::kDisparityValidPx) valid++, right += std::fabs(v - 9.0f) <= 0.5f;
    CHECK(valid > d.size() / 3);
    CHECK(right > valid * 9 / 10);
  }
}

TEST_CASE("a matcher is reused: a control change gives what a new matcher gives") {
  const Pair p = shifted(192, 40, 5);  // wider than the default 128 disparities
  classical::Matcher reused(Kind::sgbm, p.h, p.w);
  run(reused, p);
  const cv::Mat *raw_before = &reused.raw();
  const uint8_t *data_before = reused.raw().data;
  CHECK(reused.control_set("num_disparities", 16) == 16);
  CHECK(reused.control_set("block_size", 7) == 7);
  CHECK(reused.control_set("mode", 0) == 0);
  const std::vector<float> a = run(reused, p);
  CHECK(&reused.raw() == raw_before);
  CHECK(reused.raw().data == data_before);  // the int16 output's buffer stays
  classical::Matcher fresh(Kind::sgbm, p.h, p.w);
  fresh.control_set("num_disparities", 16);
  fresh.control_set("block_size", 7);
  fresh.control_set("mode", 0);
  const std::vector<float> b = run(fresh, p);
  CHECK(std::memcmp(a.data(), b.data(), a.size() * 4) == 0);
  reused.controls_reset();
  CHECK(reused.control("num_disparities") == 128);
  CHECK(reused.control("mode") == 2);
}

TEST_CASE("SGBM's automatic P1 and P2 follow the block size; P2 stays above P1") {
  classical::Matcher m(Kind::sgbm, 10, 10);
  CHECK(m.params().p1 == 8 * 25);
  CHECK(m.params().p2 == 32 * 25);
  m.control_set("block_size", 9);
  CHECK(m.params().p1 == 8 * 81);
  m.control_set("P1", 500);
  m.control_set("P2", 400);
  CHECK(m.params().p2 == 501);
}

TEST_CASE("the output region and its stride") {
  const Pair p = shifted(96, 32, 4);
  classical::Matcher m(Kind::stereo_bm, p.h, p.w);
  m.control_set("num_disparities", 16);
  const std::vector<float> whole = run(m, p);
  const classical::ValidRegion region{5, 3, 80, 20};
  const int32_t stride_floats = 85;
  std::vector<float> out(static_cast<size_t>(stride_floats) * region.valid_h, -77.0f);
  m.compute(left_of(p), right_of(p), region, out.data(), stride_floats * 4);
  for (int32_t y = 0; y < region.valid_h; y++) {
    for (int32_t x = 0; x < region.valid_w; x++)
      CHECK(out[static_cast<size_t>(y * stride_floats + x)] ==
            whole[static_cast<size_t>((y + region.pad_y) * p.w + x + region.pad_x)]);
    for (int32_t x = region.valid_w; x < stride_floats; x++) CHECK(out[static_cast<size_t>(y * stride_floats + x)] == -77.0f);
  }
}

TEST_CASE("refusals") {
  CHECK(code_of([] { classical::Matcher(Kind::sgbm, 0, 10); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([] { classical::Matcher(Kind::stereo_bm, 10, -1); }) == DEPZ_E_INVALID_ARGUMENT);
  classical::Matcher m(Kind::stereo_bm, 40, 96);
  CHECK(code_of([&] { m.control_set("no_such_control", 1); }) == DEPZ_E_NOT_FOUND);
  CHECK(code_of([&] { m.control("mode"); }) == DEPZ_E_NOT_FOUND);  // SGBM's, not StereoBM's
  CHECK(code_of([&] { m.control_set("pre_filter_type", 2); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { m.control_set("pre_filter_type", NAN); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(m.control("pre_filter_type") == 1);  // a refused value changes nothing
  const Pair p = shifted(96, 40, 3), other = shifted(64, 40, 3);
  std::vector<float> out(96 * 40);
  CHECK(code_of([&] { m.compute(left_of(other), right_of(other), {0, 0, 64, 40}, out.data(), 64 * 4); }) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { m.compute(left_of(p), right_of(p), {40, 0, 60, 40}, out.data(), 60 * 4); }) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { m.compute(left_of(p), right_of(p), {0, 0, 96, 40}, out.data(), 95 * 4); }) ==
        DEPZ_E_INVALID_ARGUMENT);
  // OpenCV refuses a block not smaller than the picture (the reference's cv2.error); details name it.
  m.control_set("block_size", 41);
  CHECK(code_of([&] { m.compute(left_of(p), right_of(p), {0, 0, 96, 40}, out.data(), 96 * 4); }) ==
        DEPZ_E_INVALID_ARGUMENT);
  try {
    m.compute(left_of(p), right_of(p), {0, 0, 96, 40}, out.data(), 96 * 4);
  } catch (const detail::DepzError &e) {
    CHECK(e.details().find("\"opencv\"") != std::string::npos);
  }
  // ... and the matcher works again once the control is back in range.
  m.control_set("block_size", 9);
  CHECK(code_of([&] { m.compute(left_of(p), right_of(p), {0, 0, 96, 40}, out.data(), 96 * 4); }) == DEPZ_OK);
}

namespace depz::classical {
// The seam of classical_stereo.hpp: a matcher OpenCV refuses to make.
struct MatcherTestAccess {
  static void refuse_to_make(Matcher &m, bool on) { m.factory_for_tests_ = on ? &refuse : nullptr; }
  static const cv::StereoMatcher *matcher(const Matcher &m) { return m.matcher_.get(); }
  static cv::Ptr<cv::StereoMatcher> refuse(const Matcher &) {
    CV_Error(cv::Error::StsBadArg, "refused");
  }
};
}  // namespace depz::classical

TEST_CASE("a value OpenCV refuses to make the matcher with is rolled back (test_value_the_matcher_refuses_is_rolled_back)") {
  using classical::MatcherTestAccess;
  classical::Matcher m(Kind::sgbm, 40, 96);
  const int32_t before = m.control("block_size");
  m.control_set("block_size", before);                    // the matcher made
  const cv::StereoMatcher *made = MatcherTestAccess::matcher(m);
  REQUIRE(made != nullptr);
  MatcherTestAccess::refuse_to_make(m, true);
  try {
    m.control_set("block_size", before + 2);
    FAIL("not refused");
  } catch (const detail::DepzError &e) {
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
    CHECK(e.details().find("\"kept\": " + std::to_string(before)) != std::string::npos);
  }
  CHECK(m.control("block_size") == before);               // the value kept ...
  CHECK(MatcherTestAccess::matcher(m) == made);           // ... and the matcher
  CHECK(m.params().block_size == before);
  MatcherTestAccess::refuse_to_make(m, false);
  CHECK(m.control_set("block_size", before + 2) == before + 2);
  CHECK(MatcherTestAccess::matcher(m) != made);
  CHECK(m.params().block_size == before + 2);
}

TEST_CASE("StereoBM with its left-right check runs (its output is not reproducible: no vector)") {
  const Pair p = shifted(112, 40, 6);
  classical::Matcher m(Kind::stereo_bm, p.h, p.w);
  m.control_set("num_disparities", 16);
  m.control_set("disp12_max_diff", 1);
  const std::vector<float> d = run(m, p);
  size_t valid = 0;
  for (float v : d) valid += v > depth::kDisparityValidPx;
  CHECK(valid > 0);
}

TEST_CASE("the disparity offset: no value is 0, a shift zeroes what is not a match") {
  std::vector<float> d = {-1.0f, 0.1f, 0.5f, NAN, INFINITY, 0.05f};
  depth::add_disparity_offset(d.data(), 6, 1, 24, 0);  // the rule alone (R10 M3)
  CHECK(d == std::vector<float>{0.0f, 0.1f, 0.5f, 0.0f, 0.0f, 0.05f});
  depth::add_disparity_offset(d.data(), 6, 1, 24, 2);
  CHECK(d == std::vector<float>{0.0f, 0.0f, 2.5f, 0.0f, 0.0f, 0.0f});
}

TEST_CASE("the left-right check keeps consistent pixels and refuses a region outside the canvas") {
  // A constant disparity of 2: the right eye's own map is 2 too; mirrored, it is the same.
  const int32_t w = 12, h = 3;
  std::vector<float> left(w * h, 2.0f), mirrored(w * h, 2.0f), out(w * h, -5.0f);
  depth::LeftRightCheck lr;
  lr.run(left.data(), mirrored.data(), w, h, 1.0, 0, 0, w, h, out.data(), w * 4);
  for (int32_t y = 0; y < h; y++) {
    CHECK(out[static_cast<size_t>(y * w)] == 0.0f);  // x = 0 looks at x = -2: outside the canvas
    CHECK(out[static_cast<size_t>(y * w + 1)] == 0.0f);
    for (int32_t x = 2; x < w; x++) CHECK(out[static_cast<size_t>(y * w + x)] == 2.0f);
  }
  CHECK(code_of([&] { lr.run(left.data(), mirrored.data(), w, h, 1.0, 1, 0, w, h, out.data(), w * 4); }) ==
        DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("the coercion's edges (Python's clamp, grid and round)") {
  const classical::ControlSpec *bs = classical::find_control(Kind::sgbm, "block_size");
  REQUIRE(bs != nullptr);
  CHECK(classical::coerce(*bs, 4) == 3);   // (4 - 3) / 2 = 0.5: halves to even
  CHECK(classical::coerce(*bs, 6) == 7);   // 1.5 -> 2
  CHECK(classical::coerce(*bs, NAN) == 3);  // max(3, nan) is 3
  CHECK(classical::coerce(*bs, INFINITY) == 21);
  CHECK(classical::coerce(*bs, -INFINITY) == 3);
  const classical::ControlSpec *nd = classical::find_control(Kind::sgbm, "num_disparities");
  CHECK(classical::coerce(*nd, 100) == 96);
  CHECK(classical::coerce(*nd, 104) == 112);  // (104 - 16) / 16 = 5.5: halves to even, 6
}
