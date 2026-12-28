// SPDX-License-Identifier: Apache-2.0
//
// Depth to disk (C++, depz/depz.hpp): a pipeline with the depth stage on a camera
// or a recording, each frame's depth written as a PFM file (float32, metres, 0 =
// no depth); without a calibration that gives depth, the disparity. The same
// program as depth_to_disk.c. Python: Pipeline(source, stages=[DepthStage(model)]).
//
//   depth_to_disk_cpp OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]
//
// OUT_DIR: the folder for the files, made (with its parents) when it does not exist.
// SOURCE: a recording (*.mkv), a camera serial, or "-" for the first usable camera.
// MODEL none or "": on a stereo source the classical matcher "sgbm" 360x640, on a mono
// source (one eye: an Odin) the catalog's mono model at its default variant
// (depz_model_default_mono). VARIANT default "360x640"; ENGINE default the SDK's choice;
// "" for any of them: its default. Prints the model first.
#include <depz/depz.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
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
  char *end = nullptr;
  const long frames = argc > 3 ? std::strtol(argv[3], &end, 10) : 10;
  if (argc < 2 || (end != nullptr && (*end != '\0' || end == argv[3] || frames < 1 || frames > 1000000))) {
    std::fprintf(stderr, "usage: %s OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]\n", argv[0]);
    return 2;
  }
  const std::string out_dir = argv[1];
  std::error_code mkdir_error;
  std::filesystem::create_directories(out_dir, mkdir_error);
  if (mkdir_error) {
    std::fprintf(stderr, "%s: %s\n", out_dir.c_str(), mkdir_error.message().c_str());
    return 1;
  }
  const std::string source_arg = argc > 2 ? argv[2] : "-";
  const auto given = [&](int i) { return argc > i && argv[i][0] != '\0' ? std::string(argv[i]) : std::string(); };
  std::string model = given(4), variant = given(5);  // "": by the source, below
  const std::string engine = given(6);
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
    // No model given: one for the source's eyes. Open the source to know them (the pipeline's
    // start keeps it open): two eyes take the classical matcher, one eye (a mono camera, an
    // Odin; a recording of one) the catalog's mono model - a stereo matcher refuses one eye
    // (model_needs_stereo).
    if (model.empty()) {
      source.open();
      if (source.info().is_stereo != 0) {
        model = "sgbm";
      } else {
        const depz::ModelDefault mono = depz::model_default(ctx, nullptr, /*mono=*/true);
        if (mono.has_default == 0) throw depz::DepzError(depz::ErrorCode::NOT_FOUND, "no mono model in the catalog: give MODEL");
        model = mono.family;
        if (variant.empty()) variant = mono.variant;
      }
    }
    if (variant.empty()) variant = "360x640";
    std::printf("model %s %s on %s\n", model.c_str(), variant.c_str(), engine.empty() ? "-" : engine.c_str());
    depz::Inference inf =
        depz::Inference::create(ctx, model.c_str(), variant.c_str(), engine.empty() ? nullptr : engine.c_str());
    depz::StageHandle depth = depz::make_depth_stage(inf);

    depz::PipelineConfig pc = depz::pipeline_config();
    pc.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
    pc.output_drop_policy = DEPZ_DROP_BLOCK;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {&depth}, &pc);
    pipeline.start();
    for (int i = 0; i < frames; i++) {
      depz::Frame f;
      try {
        // 60 s: a neural model's first frame carries its start (the engine's session built,
        // the network's first run), which takes long on a small or busy CPU
        f = pipeline.next(60000);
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
