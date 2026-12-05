// SPDX-License-Identifier: Apache-2.0
//
// The family `stage-failure` (contracts/sdk/stage_failure_vectors.json,
// tools/native/make_stage_failure_vectors.py): the pipeline's rule for a stage that fails
// (contracts/sdk/pipeline.md, rule 8) as the reference's Pipeline keeps it. Each case: a
// finite source of `frames` frames (a program's own, through depz_source_create_custom; its
// grab ends with DEPZ_E_END_OF_STREAM), one stage that fails with the case's code and "boom"
// on the frames `fail_on`, depz_pipeline_get until it stops giving frames. Compared: the
// frame numbers of the frames given, what ended the loop (END_OF_STREAM, the pipeline still
// running), depz_pipeline_last_error then. A C stage is synchronous: the reference's
// failures in an asynchronous stage's finish are its failures in process here.
#include <depz/depz.h>

#include <cstring>
#include <string>
#include <vector>

#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

struct Finite {
  int32_t n = 0, given = 0, w = 0, h = 0;
  std::vector<uint8_t> pixels;
};

struct Failing {
  std::vector<int32_t> fail_on;
  std::vector<depz_status> codes;
  int32_t seen = 0;
};

depz_status status_of(const std::string &name) {
  for (int32_t c = -200; c <= 200; c++)
    if (name == depz_status_name(static_cast<depz_status>(c))) return static_cast<depz_status>(c);
  return DEPZ_E_INTERNAL;
}

}  // namespace

Result run_stage_failure(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "stage_failure_vectors.json");
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = doc.at("cases").size();
    r.failures.push_back("depz_context_create failed");
    return r;
  }
  const int32_t fw = doc.at("frame_size")[0], fh = doc.at("frame_size")[1];
  for (const json &cs : doc.at("cases")) {
    Check c(r, cs.at("case").get<std::string>());
    Finite fin;
    fin.n = cs.at("frames");
    fin.w = fw;
    fin.h = fh;
    fin.pixels.assign(size_t(fw) * fh * 3, 0);
    Failing fail;
    for (const json &k : cs.at("fail_on")) fail.fail_on.push_back(k);
    for (const json &k : cs.at("code")) fail.codes.push_back(status_of(k));

    depz_source_vtable_t sv{};
    sv.struct_size = sizeof sv;
    sv.user = &fin;
    sv.open = [](void *u, depz_source_info_t *info) {
      auto *s = static_cast<Finite *>(u);
      s->given = 0;
      info->width = s->w;
      info->height = s->h;
      info->is_stereo = 1;
      info->is_live = 0;
      std::strcpy(info->name, "finite");
      return static_cast<depz_status>(DEPZ_OK);
    };
    sv.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<Finite *>(u);
      if (s->given >= s->n) {
        depz_error_set(DEPZ_E_END_OF_STREAM, "the end", nullptr);
        return static_cast<depz_status>(DEPZ_E_END_OF_STREAM);
      }
      img->data = s->pixels.data();
      img->width = s->w;
      img->height = s->h;
      img->stride_bytes = s->w * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = int64_t(++s->given) * 1000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_source *src = nullptr;
    if (!c.equal("source", depz_source_create_custom(ctx, &sv, &src), DEPZ_OK)) continue;

    depz_stage_vtable_t tv{};
    tv.struct_size = sizeof tv;
    tv.name = "failing";
    tv.streams = DEPZ_STREAM_DEPTH;
    tv.user = &fail;
    tv.process = [](void *u, depz_frame *) {
      auto *s = static_cast<Failing *>(u);
      const int32_t i = s->seen++;
      for (size_t k = 0; k < s->fail_on.size(); k++)
        if (s->fail_on[k] == i) {
          depz_error_set(s->codes[k], "boom", nullptr);
          return s->codes[k];
        }
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    depz_pipeline *p = nullptr;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_DEPTH;
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    if (c.equal("stage", depz_stage_create(&tv, &st), DEPZ_OK) &&
        c.equal("pipeline", depz_pipeline_create(src, &st, 1, &cfg, &p), DEPZ_OK) &&
        c.equal("start", depz_pipeline_start(p, nullptr, nullptr), DEPZ_OK)) {
      json delivered = json::array();
      depz_status s;
      depz_frame *f = nullptr;
      while ((s = depz_pipeline_get(p, 5000, &f)) == DEPZ_OK) {
        depz_frame_info_t fi{};
        fi.struct_size = sizeof fi;
        depz_frame_info(f, &fi);
        delivered.push_back(fi.frame_number);
        depz_frame_release(f);
      }
      c.equal("delivered", delivered.dump(), cs.at("delivered").dump());
      // the reference's get() gives None at the end of the stream, the pipeline still running
      c.equal("end", std::string(depz_status_name(s)), std::string("end_of_stream"));
      depz_error_t e{};
      e.struct_size = sizeof e;
      c.equal("last_error", depz_pipeline_last_error(p, &e), DEPZ_OK);
      const json want = cs.at("last_error");
      if (want.is_null()) {
        c.equal("no last_error", std::string(depz_status_name(e.code)), std::string(depz_status_name(DEPZ_OK)));
      } else {
        c.equal("code", std::string(depz_status_name(e.code)), want.at("code").get<std::string>());
        c.equal("message", std::string(e.message), want.at("message").get<std::string>());
      }
    }
    depz_pipeline_release(p);
    depz_stage_release(st);
    depz_source_release(src);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
