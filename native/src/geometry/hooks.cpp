// SPDX-License-Identifier: Apache-2.0
#include "geometry/hooks.hpp"

#include "timing/types.hpp"

namespace depz::geometry {

#if DEPZ_WITH_PRIVATE
const GeometryHooks *geometry_hooks() noexcept {
  static const GeometryHooks table = [] {
    GeometryHooks t{};
    depz_private_install_geometry(t);
    return t;
  }();
  return &table;
}
#else
const GeometryHooks *geometry_hooks() noexcept { return nullptr; }
#endif

}  // namespace depz::geometry

namespace depz::timing {

const char *ref_event_name(RefEvent e) noexcept {
  switch (e) {
    case RefEvent::pts: return "pts";
    case RefEvent::first_data: return "first_data";
    case RefEvent::eof: return "eof";
    case RefEvent::next_pts: return "next_pts";
    case RefEvent::arrival: return "arrival";
  }
  return "arrival";
}

}  // namespace depz::timing
