// SPDX-License-Identifier: Apache-2.0
//
// depz_filter_* (depth.h): the standard filters (filters.hpp) behind the C API. A standalone
// filter's controls go through the same owner as DEPZ_SCOPE_FILTER of a depth stage
// (filters/filter_controls.hpp FilterControls: one coercion, the filter's own rules).
// depz_pipeline_filter_reset asks the pipeline's depth stage, through libdepz's internal
// table (common/image_ops.h pipeline_filter_reset).
#include <depz/depth.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <string>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "filters/filter_controls.hpp"
#include "common/image_ops.h"
#include "filters/filters.hpp"

struct depz_filter {
  explicit depz_filter(std::unique_ptr<depz::filters::Filter> filter) : f(std::move(filter)), controls(*f) {}
  std::unique_ptr<depz::filters::Filter> f;
  depz::filters::FilterControls controls;  // over *f: the DEPZ_SCOPE_FILTER owner's code
};

namespace {

namespace fl = depz::filters;
using depz::detail::DepzError;
using depz::detail::guarded;
using depz::detail::json_string;
using depz::detail::null_argument;

bool is_bool(const fl::ControlDef &c) { return std::strcmp(c.type, "bool") == 0; }

nlohmann::json number_or_null(double v) {
  return std::isnan(v) ? nlohmann::json(nullptr) : nlohmann::json(v);
}

nlohmann::json typed(const fl::ControlDef &c, double v) {
  if (is_bool(c)) return v != 0.0;
  if (std::strcmp(c.type, "int") == 0) return static_cast<int64_t>(v);
  return v;
}

}  // namespace

extern "C" {

DEPZ_DEPTH_API depz_status depz_filter_create(depz_context *ctx, const char *slug, depz_filter **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return null_argument("ctx");
    if (slug == nullptr) return null_argument("slug");
    std::unique_ptr<fl::Filter> f = fl::make(slug);
    if (!f) {
      std::string valid;
      for (const char *s : fl::chain_slugs()) valid += std::string(valid.empty() ? "" : ", ") + json_string(s);
      throw DepzError(DEPZ_E_NOT_FOUND, std::string("no standard filter ") + slug,
                      "{\"filter\": " + json_string(slug) + ", \"valid\": [" + valid + "]}");
    }
    *out = new depz_filter(std::move(f));
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API void depz_filter_release(depz_filter *f) {
  depz::detail::guarded_void([&] {
    delete f;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_slugs(char *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    nlohmann::json a = nlohmann::json::array();
    for (const char *s : fl::chain_slugs()) a.push_back(s);
    return depz::detail::write_text(a.dump(), buf, cap, needed);
  });
}

DEPZ_DEPTH_API depz_status depz_filter_info(const depz_filter *f, char *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    nlohmann::json controls = nlohmann::json::array();
    for (const fl::ControlDef &c : f->f->controls())
      controls.push_back({{"name", c.name},
                          {"type", c.type},
                          {"label", c.label},
                          {"unit", c.unit},
                          {"min", number_or_null(c.min)},
                          {"max", number_or_null(c.max)},
                          {"step", number_or_null(c.step)},
                          {"default", typed(c, c.default_value)},
                          {"value", typed(c, f->f->get(c.name))}});
    const nlohmann::json info = {{"slug", f->f->slug()},
                                 {"label", f->f->label()},
                                 {"operates_on", fl::domain_name(f->f->domain())},
                                 {"controls", controls}};
    return depz::detail::write_text(info.dump(), buf, cap, needed);
  });
}

DEPZ_DEPTH_API depz_status depz_filter_domain_of(const depz_filter *f, depz_filter_domain *out) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (out == nullptr) return null_argument("out");
    switch (f->f->domain()) {
      case fl::Domain::disparity: *out = DEPZ_FILTER_DISPARITY; break;
      case fl::Domain::depth: *out = DEPZ_FILTER_DEPTH; break;
      case fl::Domain::point_cloud: *out = DEPZ_FILTER_POINT_CLOUD; break;
    }
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_set_context(depz_filter *f, const depz_filter_context_t *context) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    depz_filter_context_t c = depz::detail::read_in<depz_filter_context_t>(context, [](depz_filter_context_t *v) {
      *v = {};
      v->struct_size = sizeof *v;
      v->disparity_ceiling_px = std::numeric_limits<double>::quiet_NaN();
    });
    fl::Context ctx;
    ctx.left_room_px = c.left_room_px;
    ctx.disparity_floor_px = c.disparity_floor_px;
    if (!std::isnan(c.disparity_ceiling_px)) ctx.disparity_ceiling_px = c.disparity_ceiling_px;
    f->f->set_context(ctx);
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_apply(depz_filter *f, float *data, int32_t width, int32_t height,
                                             int64_t stride_bytes) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (data == nullptr) return null_argument("data");
    const int64_t row = int64_t(width) * (f->f->domain() == fl::Domain::point_cloud ? 3 : 1) * int64_t(sizeof(float));
    if (width <= 0 || height <= 0 || stride_bytes < row)
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a map of no size or a stride shorter than a row",
                      "{\"width\": " + std::to_string(width) + ", \"height\": " + std::to_string(height) +
                          ", \"stride_bytes\": " + std::to_string(stride_bytes) + "}");
    f->f->apply(data, width, height, stride_bytes);
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_reset(depz_filter *f) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    f->f->reset();
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_controls_count(const depz_filter *f, int32_t *count) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (count == nullptr) return null_argument("count");
    *count = static_cast<int32_t>(f->controls.definitions().size());
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_controls_at(const depz_filter *f, int32_t i, depz_control_t *out) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (out == nullptr) return null_argument("out");
    const auto defs = f->controls.definitions();
    if (i < 0 || static_cast<size_t>(i) >= defs.size())
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such control of the filter",
                      "{\"index\": " + std::to_string(i) + ", \"count\": " + std::to_string(defs.size()) + "}");
    depz::controls::fill(defs[static_cast<size_t>(i)], f->controls.get(defs[static_cast<size_t>(i)]), out);
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_control_get(const depz_filter *f, const char *name, depz_control_t *out) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (name == nullptr) return null_argument("name");
    if (out == nullptr) return null_argument("out");
    const depz::controls::ControlDef &c = f->controls.resolve(name);
    depz::controls::fill(c, f->controls.get(c), out);
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_filter_control_set_number(depz_filter *f, const char *name, double value) {
  return guarded([&]() -> depz_status {
    if (f == nullptr) return null_argument("f");
    if (name == nullptr) return null_argument("name");
    f->controls.set(name, value);
    return DEPZ_OK;
  });
}

DEPZ_DEPTH_API depz_status depz_pipeline_filter_reset(depz_pipeline *p, const char *slug) {
  return guarded([&]() -> depz_status {
    if (p == nullptr) return null_argument("p");
    if (slug == nullptr) return null_argument("slug");
    const depz_internal_image_ops_t *ops = depz_internal_image_ops(DEPZ_INTERNAL_IMAGE_OPS_ABI);
    if (ops == nullptr || ops->struct_size < sizeof(depz_internal_image_ops_t) || ops->pipeline_filter_reset == nullptr)
      return depz::detail::fail(DEPZ_E_INTERNAL, "libdepz is not of this build (its image table is older)");
    return ops->pipeline_filter_reset(p, slug);
  });
}

}  // extern "C"
