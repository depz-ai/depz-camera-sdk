// SPDX-License-Identifier: Apache-2.0
//
// How many rows of a JPEG are the camera's picture, written into the JPEG as a comment (FF FE,
// "DEPZ picture rows 336"). A camera at an iPhone fills the lowest rows of its picture with grey to
// give every transfer its length; its reader sees where they begin and says it here, so that the
// frame, a recording of it and its replay all know. Other programs pass over a comment.
//
// Internal: never installed.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace depz::sources {

// The rows the mark names; 0: no mark (every row is picture), or not a JPEG.
int32_t marked_rows(std::string_view payload) noexcept;

// The JPEG with the mark in front of its scan; as it was when it has no header that is understood.
std::string with_marked_rows(std::string jpeg, int32_t rows);

// Where the picture lies in one eye after its turn (EyeLayout::rotations), {x0, y0, x1, y1}: the filling is at the bottom
// of what the camera sends, at one side of an eye that was turned. w x h: the eye as turned; rows: at its scale.
std::array<int32_t, 4> picture_part(int32_t turn, int32_t w, int32_t h, int32_t rows) noexcept;

}  // namespace depz::sources
