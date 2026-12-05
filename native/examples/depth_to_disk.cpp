// SPDX-License-Identifier: Apache-2.0
//
// Depth to disk (C++, depz/depz.hpp): a pipeline with the depth stage on a camera
// or a recording, each frame's depth written as a PFM file (float32, metres, 0 =
// no depth); without a calibration that gives depth, the disparity. The same
// program as depth_to_disk.c. Python: Pipeline(source, stages=[DepthStage(model)]).
//
//   depth_to_disk_cpp OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]
//
// SOURCE: a recording (*.mkv), a camera serial, or "-" for the first usable camera.
// MODEL / VARIANT default to the classical matcher "sgbm" / "360x640".
#include <depz/depz.hpp>

#include <cstdio>
#include <fstream>
#include <string>

namespace {

bool ends_with(const std::string &s, const std::string &tail) {
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}

depz::Source open_source(const depz::Context &ctx, const std::string &arg) {
  if (ends_with(arg, ".mkv")) {
    depz::ReplayOptions ro = depz::replay_options();
    ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    ro.pace_playback = DEPZ_SWITCH_OFF;
    return depz::mkv_source(ctx, arg, &ro);
  }
  // the camera with this serial, or the first usable one; its default mode
  return depz::find_camera(ctx, arg == "-" ? "" : arg).source();
}

// PFM: "Pf", width height, -1 (little endian), then the rows bottom up.
void write_pfm(const std::string &path, const depz_image_t &img) {
  std::ofstream out(path, std::ios::binary);
  out << "Pf\n" << img.width << ' ' << img.height << "\n-1.0\n";
  for (int32_t y = img.height - 1; y >= 0; y--) {
    const char *row = static_cast<const char *>(img.data) + static_cast<size_t>(y) * img.stride_bytes;
    out.write(row, static_cast<std::streamsize>(sizeof(float) * img.width));
  }
  if (!out) throw depz::DepzError(depz::ErrorCode::IO_ERROR, "cannot write " + path);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]\n", argv[0]);
    return 2;
  }
  const std::string out_dir = argv[1];
  const std::string source_arg = argc > 2 ? argv[2] : "-";
  const int frames = argc > 3 ? std::stoi(argv[3]) : 10;
  const char *model = argc > 4 ? argv[4] : "sgbm";
  const char *variant = argc > 5 ? argv[5] : "360x640";
  const char *engine = argc > 6 ? argv[6] : nullptr;
  int written = 0;
  try {
    // The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
    // ...) as Python and C# take them: a NULL config ignores the environment.
    depz_config_t settings;
    depz_config_init(&settings);
    if (const depz_status s = depz_config_from_env(&settings)) throw depz::DepzError::last(s);
    depz::Context ctx = depz::Context::create(&settings);
    depz_inference_config_t inference_settings;  // DEPZ_MODEL_INDEX, DEPZ_TENSORRT_OPT_LEVEL
    depz_inference_config_init(&inference_settings);
    if (const depz_status s = depz_inference_config_from_env(&inference_settings))
      throw depz::DepzError::last(s);
    if (const depz_status s = depz_inference_configure(ctx.get(), &inference_settings))
      throw depz::DepzError::last(s);
    depz::Source source = open_source(ctx, source_arg);
    depz::Inference inf = depz::Inference::create(ctx, model, variant, engine);
    depz::StageHandle depth = depz::make_depth_stage(inf);

    depz::PipelineConfig pc = depz::pipeline_config();
    pc.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
    pc.output_drop_policy = DEPZ_DROP_BLOCK;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {&depth}, &pc);
    pipeline.start();
    for (int i = 0; i < frames; i++) {
      depz::Frame f;
      try {
        f = pipeline.next(10000);
      } catch (const depz::DepzError &e) {
        if (e.code() == depz::ErrorCode::END_OF_STREAM) break;
        throw;
      }
      const bool has_depth = f.has_image(DEPZ_IMAGE_DEPTH);
      const depz_image_t img = f.image(has_depth ? DEPZ_IMAGE_DEPTH : DEPZ_IMAGE_DISPARITY);
      char name[64];
      std::snprintf(name, sizeof name, "/%s_%06lld.pfm", has_depth ? "depth" : "disparity",
                    static_cast<long long>(f.info().frame_number));
      write_pfm(out_dir + name, img);
      std::printf("%s%s %dx%d\n", out_dir.c_str(), name, img.width, img.height);
      written++;
    }
    if (written == 0) {  // why: the pipeline's own last problem (a stage that failed, no frames)
      if (const auto e = pipeline.last_error())
        std::fprintf(stderr, "pipeline: %s (%s)\n", depz::code_name(e->code()), e->what());
    }
    pipeline.stop();
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "failed: %s (%s)\n", depz::code_name(e.code()), e.what());
  }
  std::printf("%d file(s) written\n", written);
  // flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1)
  std::fflush(stdout);
  return written > 0 ? 0 : 1;
}
