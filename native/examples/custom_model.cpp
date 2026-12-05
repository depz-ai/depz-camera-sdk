// SPDX-License-Identifier: Apache-2.0
//
// An own depth model (C++, depz/depz.hpp): a dummy "model" that gives a
// disparity of 4 px everywhere - the shift of the synthetic source's eyes. It
// becomes an inference like one of the catalog, the depth stage runs it in a
// pipeline, and the frames carry its disparity. Python: a DepthInferenceBase.
//
//   custom_model
#include <depz/depz.hpp>

#include <cstddef>
#include <cstdio>

#include "synthetic_source.h"

namespace {

class Dummy : public depz::Model {
 public:
  std::string slug() const override { return "dummy"; }
  std::string variant() const override { return "constant-4px"; }
  void warmup() override {}
  void infer(const depz_image_t &left, const depz_image_t *right, float *out, int32_t stride) override {
    if (right == nullptr) throw depz::DepzError(depz::ErrorCode::MODEL_NEEDS_STEREO, "dummy is a stereo model");
    for (int32_t y = 0; y < left.height; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(out) + static_cast<ptrdiff_t>(y) * stride);
      for (int32_t x = 0; x < left.width; x++) row[x] = static_cast<float>(SYNTH_SHIFT);
    }
  }
};

}  // namespace

int main() {
  try {
    // The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
    // ...) as Python and C# take them: a NULL config ignores the environment.
    depz_config_t settings;
    depz_config_init(&settings);
    if (const depz_status s = depz_config_from_env(&settings)) throw depz::DepzError::last(s);
    depz::Context ctx = depz::Context::create(&settings);
    depz::Inference model = depz::make_inference(ctx, std::make_unique<Dummy>());
    depz_inference_info_t mi = model.info();
    std::printf("model %s/%s input %dx%d (0: any)\n", mi.model, mi.variant, mi.input_width, mi.input_height);

    depz_source *raw_source = nullptr;
    if (synth_source_create(ctx.get(), 2, &raw_source) != DEPZ_OK) throw depz::DepzError::last(DEPZ_E_INTERNAL);
    depz::Source source(raw_source);
    depz::StageHandle depth = depz::make_depth_stage(model);
    std::printf("stage info: %s\n", depth.info().c_str());

    // the disparity stream (the default is depth, which needs a calibration: this source has none)
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_DISPARITY;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {&depth}, &cfg);
    pipeline.start();
    for (int i = 0; i < 2; i++) {
      depz::Frame f = pipeline.next(1000);
      depz_image_t d = f.image(DEPZ_IMAGE_DISPARITY);
      const float *centre = reinterpret_cast<const float *>(static_cast<const char *>(d.data) +
                                                            static_cast<ptrdiff_t>(d.height / 2) * d.stride_bytes) +
                            d.width / 2;
      std::printf("frame %lld: disparity %dx%d, centre %.1f px\n", static_cast<long long>(f.info().frame_number),
                  d.width, d.height, *centre);
      if (*centre != static_cast<float>(SYNTH_SHIFT)) {
        std::fflush(stdout);
        return 1;
      }
    }
    pipeline.stop();
    // flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1)
    std::fflush(stdout);
    return 0;
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "failed: %s (%s) %s\n", depz::code_name(e.code()), e.what(), e.details().c_str());
    return 1;
  }
}
