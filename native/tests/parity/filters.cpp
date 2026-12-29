// SPDX-License-Identifier: Apache-2.0
//
// The family `filters` (contracts/filters/vectors.json, tools/native/make_filter_vectors.py):
// the standard filters through the C API, bit for bit (a NaN matches any NaN): their facts
// and controls (depz_filter_*); the control_set sequences through DEPZ_SCOPE_FILTER of a
// depth stage (depz_control_*: the values stored, refused, and every control after each)
// and through a standalone filter's own controls (depz_filter_control_*: the number steps;
// a text step, which only the scope takes, is given there as the number it stored); and
// runs of set / context / reset / apply steps on a standalone depz_filter. Each map is
// applied inside a wider buffer (a stride) whose padding must stay untouched.
#include <depz/depth.h>
#include <depz/inference.h>

#include <cstring>
#include <string>
#include <vector>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

std::string last_error_text() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return std::string(depz_status_name(e.code)) + ": " + e.message;
}

std::vector<float> floats_b64(const std::string &text) {
  const std::vector<uint8_t> b = base64(text);
  std::vector<float> v(b.size() / 4);
  std::memcpy(v.data(), b.data(), v.size() * 4);
  return v;
}

// The same float32 bits, or both NaN.
bool same(float a, float b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  uint32_t x, y;
  std::memcpy(&x, &a, 4);
  std::memcpy(&y, &b, 4);
  return x == y;
}

struct Filter {
  depz_filter *f = nullptr;
  ~Filter() { depz_filter_release(f); }
};

json info_of(const depz_filter *f) {
  size_t needed = 0;
  depz_filter_info(f, nullptr, 0, &needed);
  std::string buf(needed, '\0');
  if (depz_filter_info(f, buf.data(), buf.size(), &needed) != DEPZ_OK) return nullptr;
  return json::parse(buf.c_str());
}

// A stored value as the vectors have it (NaN and the infinities as text).
bool same_value(double got, const json &want) {
  const double w = number(want);
  return got == w || (std::isnan(got) && std::isnan(w));
}

bool values_equal(const json &got, const json &want) {
  if (got.size() != want.size()) return false;
  for (const auto &[k, v] : want.items()) {
    if (!got.contains(k)) return false;
    const json &g = got.at(k);
    if (v.is_boolean() != g.is_boolean()) return false;
    if (!same_value(number(g), v)) return false;
  }
  return true;
}

// A pipeline with a depth stage (an own model, a still source; never started): its FILTER
// scope holds a fresh default chain.
struct ScopePipeline {
  depz_pipeline *p = nullptr;
  std::vector<uint8_t> pixels = std::vector<uint8_t>(size_t(64) * 32 * 3, 0);
  explicit ScopePipeline(depz_context *ctx) {
    depz_model_vtable_t mv{};
    mv.struct_size = sizeof mv;
    mv.slug = "filters-scope";
    mv.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_inference *inf = nullptr;
    if (depz_inference_create_custom(ctx, &mv, &inf) != DEPZ_OK) return;
    depz_stage *depth = nullptr;
    const depz_status st = depz_depth_stage_create(inf, &depth);
    depz_inference_release(inf);
    if (st != DEPZ_OK) return;
    depz_source_vtable_t sv{};
    sv.struct_size = sizeof sv;
    sv.user = this;
    sv.open = [](void *, depz_source_info_t *info) {
      info->width = 64;
      info->height = 32;
      info->is_stereo = 1;
      info->is_live = 0;
      std::strcpy(info->name, "still");
      return static_cast<depz_status>(DEPZ_OK);
    };
    sv.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<ScopePipeline *>(u);
      img->data = s->pixels.data();
      img->width = 64;
      img->height = 32;
      img->stride_bytes = 64 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = 0;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_source *src = nullptr;
    if (depz_source_create_custom(ctx, &sv, &src) == DEPZ_OK) {
      if (depz_pipeline_create(src, &depth, 1, nullptr, &p) != DEPZ_OK) p = nullptr;
      depz_source_release(src);
    }
    depz_stage_release(depth);
  }
  ~ScopePipeline() { depz_pipeline_release(p); }
};

// controls_to_dict() of a filter of the stage's chain, as the vectors have it.
json typed_value(const depz_control_t &c) {
  if (c.type == DEPZ_CONTROL_BOOL) return c.value != 0.0;
  if (c.type == DEPZ_CONTROL_INT) return static_cast<int64_t>(c.value);
  return c.value;
}

// Every control of a standalone filter, its value in force.
json own_values(const depz_filter *f) {
  json out = json::object();
  int32_t n = 0;
  if (depz_filter_controls_count(f, &n) != DEPZ_OK) return nullptr;
  for (int32_t i = 0; i < n; i++) {
    depz_control_t c{};
    c.struct_size = sizeof c;
    if (depz_filter_controls_at(f, i, &c) != DEPZ_OK) return nullptr;
    out[c.name] = typed_value(c);
  }
  return out;
}

json scope_values(depz_pipeline *p, const std::string &slug) {
  json out = json::object();
  size_t n = 0;
  if (depz_controls_count(p, DEPZ_SCOPE_FILTER, slug.c_str(), &n) != DEPZ_OK) return nullptr;
  for (size_t i = 0; i < n; i++) {
    depz_control_t c{};
    c.struct_size = sizeof c;
    if (depz_controls_at(p, DEPZ_SCOPE_FILTER, slug.c_str(), i, &c) != DEPZ_OK) return nullptr;
    if (c.type == DEPZ_CONTROL_BOOL)
      out[c.name] = c.value != 0.0;
    else if (c.type == DEPZ_CONTROL_INT)
      out[c.name] = static_cast<int64_t>(c.value);
    else
      out[c.name] = c.value;
  }
  return out;
}

}  // namespace

Result run_filters(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "filters" / "vectors.json");
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = 1;
    r.failures.push_back("depz_context_create: " + last_error_text());
    return r;
  }
  struct Ctx {
    depz_context *c;
    ~Ctx() { depz_context_release(c); }
  } hold{ctx};

  {
    Check c(r, "chain");
    size_t needed = 0;
    depz_filter_slugs(nullptr, 0, &needed);
    std::string buf(needed, '\0');
    c.truth("depz_filter_slugs", depz_filter_slugs(buf.data(), buf.size(), &needed) == DEPZ_OK);
    json want = json::array();
    for (const json &f : doc.at("filters")) want.push_back(f.at("slug"));
    c.equal("slugs", json::parse(buf.c_str()).dump(), want.dump());
  }
  for (const json &facts : doc.at("filters")) {
    const std::string slug = facts.at("slug");
    Check c(r, "facts " + slug);
    Filter f;
    const bool made = depz_filter_create(ctx, slug.c_str(), &f.f) == DEPZ_OK;
    if (!c.truth("create: " + last_error_text(), made)) continue;
    const json info = info_of(f.f);
    c.equal("label", info.at("label").get<std::string>(), facts.at("label").get<std::string>());
    c.equal("operates_on", info.at("operates_on").get<std::string>(), facts.at("operates_on").get<std::string>());
    depz_filter_domain d = -1;
    depz_filter_domain_of(f.f, &d);
    const std::string on = facts.at("operates_on");
    c.equal("domain", d,
            on == "disparity" ? DEPZ_FILTER_DISPARITY : on == "depth" ? DEPZ_FILTER_DEPTH : DEPZ_FILTER_POINT_CLOUD);
    const json &got = info.at("controls"), &want = facts.at("controls");
    if (!c.equal("controls", got.size(), want.size())) continue;
    for (size_t i = 0; i < want.size(); i++) {
      const std::string at = "control " + want[i].at("name").get<std::string>() + " ";
      for (const char *k : {"name", "type", "label", "unit"})
        c.equal(at + k, got[i].at(k).get<std::string>(), want[i].at(k).get<std::string>());
      for (const char *k : {"min", "max", "step", "default"}) {
        const json &g = got[i].at(k), &w = want[i].at(k);
        const bool ok = (g.is_null() && w.is_null()) || (g.is_boolean() && w.is_boolean() && g == w) ||
                        (g.is_number() && w.is_number() && same_value(g.get<double>(), w));
        c.truth(at + k + ": " + g.dump() + " != " + w.dump(), ok);
      }
    }
  }
  {
    Check c(r, "unknown filter");
    depz_filter *f = nullptr;
    c.equal("status", depz_filter_create(ctx, "median", &f), DEPZ_E_NOT_FOUND);
    c.truth("no filter", f == nullptr);
  }

  for (const json &seq : doc.at("controls")) {
    const std::string slug = seq.at("filter");
    ScopePipeline sp(ctx);  // a fresh chain: the reference's fresh filter
    if (sp.p == nullptr) {
      Check(r, "controls " + slug).fail("pipeline: " + last_error_text());
      continue;
    }
    size_t k = 0;
    for (const json &st : seq.at("steps")) {
      const std::string name = st.at("name");
      Check c(r, "controls " + slug + " #" + std::to_string(k++) + " " + name + " " + st.at("given").dump());
      const json &given = st.at("given");
      const depz_status s =
          given.is_object()
              ? depz_control_set_text(sp.p, DEPZ_SCOPE_FILTER, slug.c_str(), name.c_str(),
                                      given.at("text").get<std::string>().c_str())
              : depz_control_set_number(sp.p, DEPZ_SCOPE_FILTER, slug.c_str(), name.c_str(), number(given));
      if (st.contains("refused")) {
        const std::string want = st.at("refused");
        c.equal("refused", std::string(depz_status_name(s)), want);
      } else if (c.equal("status " + last_error_text(), s, DEPZ_OK)) {
        // the value stored: control_set's return (the value in force after the filter's rules)
        depz_control_t got{};
        got.struct_size = sizeof got;
        const double stored = depz_control_get(sp.p, DEPZ_SCOPE_FILTER, slug.c_str(), name.c_str(), &got) == DEPZ_OK
                                  ? got.value
                                  : NAN;
        c.truth("returned " + std::to_string(stored) + " != " + st.at("stored").dump(),
                same_value(stored, st.at("stored")));
      }
      const json after = scope_values(sp.p, slug);
      c.truth("after " + after.dump() + " != " + st.at("after").dump(), values_equal(after, st.at("after")));
    }
  }

  // the same sequences on a standalone filter's own controls (Filter.control_set / _get)
  for (const json &seq : doc.at("controls")) {
    const std::string slug = seq.at("filter");
    Filter f;
    if (depz_filter_create(ctx, slug.c_str(), &f.f) != DEPZ_OK) {
      Check(r, "own controls " + slug).fail("create: " + last_error_text());
      continue;
    }
    size_t k = 0;
    for (const json &st : seq.at("steps")) {
      const std::string name = st.at("name");
      Check c(r, "own controls " + slug + " #" + std::to_string(k++) + " " + name + " " + st.at("given").dump());
      const json &given = st.at("given");
      if (given.is_object()) {  // a text: the scope's alone; the number it stored keeps the sequence
        if (!st.contains("refused"))
          c.equal("stored as a number", depz_filter_control_set_number(f.f, name.c_str(), number(st.at("stored"))),
                  DEPZ_OK);
        continue;
      }
      const depz_status s = depz_filter_control_set_number(f.f, name.c_str(), number(given));
      if (st.contains("refused")) {
        c.equal("refused", std::string(depz_status_name(s)), st.at("refused").get<std::string>());
      } else if (c.equal("status " + last_error_text(), s, DEPZ_OK)) {
        depz_control_t got{};
        got.struct_size = sizeof got;
        const double stored = depz_filter_control_get(f.f, name.c_str(), &got) == DEPZ_OK ? got.value : NAN;
        c.truth("returned " + std::to_string(stored) + " != " + st.at("stored").dump(),
                same_value(stored, st.at("stored")));
      }
      const json after = own_values(f.f);
      c.truth("after " + after.dump() + " != " + st.at("after").dump(), values_equal(after, st.at("after")));
    }
  }

  for (const json &run : doc.at("runs")) {
    const std::string name = run.at("case"), slug = run.at("filter");
    Check c(r, "run " + name);
    Filter f;
    const bool made = depz_filter_create(ctx, slug.c_str(), &f.f) == DEPZ_OK;
    if (!c.truth("create: " + last_error_text(), made)) continue;
    depz_filter_domain d = 0;
    depz_filter_domain_of(f.f, &d);
    const int32_t ch = d == DEPZ_FILTER_POINT_CLOUD ? 3 : 1;
    size_t k = 0;
    for (const json &st : run.at("steps")) {
      const std::string at = "step " + std::to_string(k++);
      if (st.contains("set")) {
        const std::string control = st.at("set")[0];
        if (c.equal(at + " set", depz_filter_control_set_number(f.f, control.c_str(), number(st.at("set")[1])),
                    DEPZ_OK)) {
          depz_control_t got{};
          got.struct_size = sizeof got;
          const double stored = depz_filter_control_get(f.f, control.c_str(), &got) == DEPZ_OK ? got.value : NAN;
          c.truth(at + " stored", same_value(stored, st.at("stored")));
        }
      } else if (st.contains("context")) {
        const json &x = st.at("context");
        depz_filter_context_t fc{};
        fc.struct_size = sizeof fc;
        fc.left_room_px = x.at("left_room_px");
        fc.disparity_floor_px = x.at("disparity_floor_px");
        fc.disparity_ceiling_px = x.at("disparity_ceiling_px").is_null() ? NAN : x.at("disparity_ceiling_px").get<double>();
        c.equal(at + " context", depz_filter_set_context(f.f, &fc), DEPZ_OK);
      } else if (st.contains("reset")) {
        c.equal(at + " reset", depz_filter_reset(f.f), DEPZ_OK);
      } else {
        const int32_t w = st.at("width"), h = st.at("height");
        const std::vector<float> in = floats_b64(st.at("apply")), want = floats_b64(st.at("out"));
        if (!c.equal(at + " size", in.size(), size_t(w) * h * ch)) break;
        // inside a wider buffer: 5 values of padding per row, a pattern that must stay
        const size_t row = size_t(w) * ch, stride = row + 5;
        std::vector<float> buf(stride * h, -12345.5f);
        for (int32_t y = 0; y < h; y++) std::memcpy(&buf[y * stride], &in[y * row], row * 4);
        const depz_status applied = depz_filter_apply(f.f, buf.data(), w, h, int64_t(stride * 4));
        if (!c.equal(at + " apply " + last_error_text(), applied, DEPZ_OK)) break;
        size_t bad = 0, first = 0;
        bool pad_ok = true;
        for (int32_t y = 0; y < h; y++) {
          for (size_t x = 0; x < row; x++)
            if (!same(buf[y * stride + x], want[y * row + x]) && bad++ == 0) first = y * row + x;
          for (size_t x = row; x < stride; x++) pad_ok = pad_ok && buf[y * stride + x] == -12345.5f;
        }
        c.truth(at + " padding untouched", pad_ok);
        if (bad > 0) {
          const size_t y = first / row, x = first % row;
          c.fail(at + ": " + std::to_string(bad) + " values differ; first at " + std::to_string(first) + ": " +
                 std::to_string(buf[y * stride + x]) + " != " + std::to_string(want[first]) + " (in " +
                 std::to_string(in[first]) + ")");
        }
      }
    }
  }
  return r;
}

}  // namespace depz::parity
