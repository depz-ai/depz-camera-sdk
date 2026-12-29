// SPDX-License-Identifier: Apache-2.0
//
// common/stage_geometry.hpp: the pipeline prepares its stages again only when the geometry they
// get changed. Equal geometries whose padding bytes differ are the same (a memcmp said they were
// not: parity.canvas saw two prepares where the reference makes one); NaN equals NaN; a change of
// any field is a change.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstring>
#include <new>

#include "common/stage_geometry.hpp"

namespace {

// A geometry written field by field into storage whose every byte was `fill` first: the
// padding keeps `fill`.
depz_stage_geometry_t *build(unsigned char *storage, unsigned char fill) {
  std::memset(storage, fill, sizeof(depz_stage_geometry_t));
  auto *g = reinterpret_cast<depz_stage_geometry_t *>(storage);
  g->struct_size = sizeof *g;
  g->canvas_width = 512;
  g->canvas_height = 256;
  g->fx = 400.5;
  g->fy = 400.5;
  g->cx = 255.25;
  g->cy = 127.75;
  g->baseline_m = 0.06;
  g->px_per_rad_x = g->px_per_rad_y = std::nan("");  // a pinhole canvas: none
  g->eye_rotations_deg[0] = g->eye_rotations_deg[1] = 0;
  g->eyes_swapped = 0;
  g->is_stereo = 1;
  g->is_rectified = 1;
  g->eye = DEPZ_EYE_LEFT;
  g->has_layout = 1;
  g->layout_scale = 0.8;
  g->layout_valid_w = 512;
  g->layout_valid_h = 230;
  g->layout_pad_x = 0;
  g->layout_pad_y = 13;
  g->layout_eye_w = 640;
  g->layout_eye_h = 360;
  g->layout_frame_x = g->layout_frame_y = g->layout_frame_w = g->layout_frame_h = 0;
  g->layout_right_shift_px = 0;
  g->layout_eye = DEPZ_EYE_LEFT;
  g->layout_canvas_width = 512;
  g->layout_canvas_height = 256;
  g->layout_is_view = 0;
  g->layout_is_border_replicate = 0;
  return g;
}

}  // namespace

TEST_CASE("equal geometries with different padding are the same") {
  alignas(depz_stage_geometry_t) unsigned char a[sizeof(depz_stage_geometry_t)];
  alignas(depz_stage_geometry_t) unsigned char b[sizeof(depz_stage_geometry_t)];
  const depz_stage_geometry_t *ga = build(a, 0x00);
  const depz_stage_geometry_t *gb = build(b, 0xAA);
  // the structs have padding, and it differs here: what the memcmp compared
  REQUIRE(std::memcmp(ga, gb, sizeof *ga) != 0);
  CHECK(depz::detail::same_geometry(*ga, *gb));
}

TEST_CASE("NaN intrinsics equal NaN; a geometry without a layout ignores the layout") {
  alignas(depz_stage_geometry_t) unsigned char a[sizeof(depz_stage_geometry_t)];
  alignas(depz_stage_geometry_t) unsigned char b[sizeof(depz_stage_geometry_t)];
  depz_stage_geometry_t *ga = build(a, 0x00);
  depz_stage_geometry_t *gb = build(b, 0xAA);
  ga->fx = ga->fy = ga->cx = ga->cy = ga->baseline_m = std::nan("");
  gb->fx = gb->fy = gb->cx = gb->cy = gb->baseline_m = std::nan("");
  CHECK(depz::detail::same_geometry(*ga, *gb));
  ga->has_layout = gb->has_layout = 0;
  gb->layout_pad_y = 99;
  CHECK(depz::detail::same_geometry(*ga, *gb));
}

TEST_CASE("any field changed is a change") {
  alignas(depz_stage_geometry_t) unsigned char a[sizeof(depz_stage_geometry_t)];
  alignas(depz_stage_geometry_t) unsigned char b[sizeof(depz_stage_geometry_t)];
  const depz_stage_geometry_t *ga = build(a, 0x00);
  depz_stage_geometry_t *gb = build(b, 0x00);
  REQUIRE(depz::detail::same_geometry(*ga, *gb));
  const auto changed = [&](auto edit) {
    build(b, 0x00);
    edit(*gb);
    return !depz::detail::same_geometry(*ga, *gb);
  };
  CHECK(changed([](depz_stage_geometry_t &g) { g.canvas_width = 640; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.fx = 401.0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.fx = std::nan(""); }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.baseline_m = 0.061; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.eye = DEPZ_EYE_RIGHT; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_pad_y = 14; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_scale = 0.75; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_right_shift_px = 8; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_eye = DEPZ_EYE_RIGHT; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_is_border_replicate = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.px_per_rad_x = 300.0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.px_per_rad_y = 300.0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_is_view = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.canvas_height = 99; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.fy = 401.5; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.cx = 1.5; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.cy = 1.5; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.eye_rotations_deg[0] = 180; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.eye_rotations_deg[1] = 180; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.eyes_swapped = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.is_stereo = 0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.is_rectified = 0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.has_layout = 0; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_valid_w = 511; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_valid_h = 229; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_pad_x = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_eye_w = 641; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_eye_h = 361; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_frame_x = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_frame_y = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_frame_w = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_frame_h = 1; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_canvas_width = 513; }));
  CHECK(changed([](depz_stage_geometry_t &g) { g.layout_canvas_height = 257; }));
}
