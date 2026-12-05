// SPDX-License-Identifier: Apache-2.0
//
// An own pipeline stage (C++, depz/depz.hpp): a pass-through stage that hands
// the left eye on as the rectified left image unchanged and counts the frames
// it saw. Python: a Stage with name, streams, prepare(geometry), process(frame),
// info().
//
//   custom_stage
#include <depz/depz.hpp>

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

// A synthetic stereo camera (C++, depz::FrameSource): `count` frames of 2 x 64 x 48 BGR8, the
// right eye seeing the scene 4 pixels to the left. The C examples use synthetic_source.h.
class Synthetic : public depz::FrameSource {
 public:
  explicit Synthetic(int count) : count_(count), pixels_(static_cast<size_t>(kH) * 2 * kW * 3) {}
  void open(depz::SourceInfo &info) override {
    next_ = 0;
    std::snprintf(info.name, sizeof info.name, "synthetic");
    info.width = 2 * kW;
    info.height = kH;
    info.fps = 30.0;
    info.is_live = 1;
    info.is_stereo = 1;
  }
  bool grab(int32_t, depz_image_t &image, int64_t &pts_us) override {
    if (next_ >= count_) throw depz::DepzError(depz::ErrorCode::END_OF_STREAM, "no more frames");
    for (int y = 0; y < kH; y++)
      for (int x = 0; x < kW; x++) {
        const auto v = static_cast<unsigned char>((x * 4 + y + next_ * 16) & 0xFF);
        for (int c = 0; c < 3; c++) {
          pixels_[(static_cast<size_t>(y) * 2 * kW + x) * 3 + c] = v;
          if (x - 4 >= 0) pixels_[(static_cast<size_t>(y) * 2 * kW + kW + x - 4) * 3 + c] = v;
        }
      }
    image.data = pixels_.data();
    image.width = 2 * kW;
    image.height = kH;
    image.stride_bytes = 2 * kW * 3;
    image.format = DEPZ_PIX_BGR8;
    pts_us = static_cast<int64_t>(next_++) * 33333;
    return true;
  }

 private:
  static constexpr int kW = 64, kH = 48;
  int count_, next_ = 0;
  std::vector<unsigned char> pixels_;
};

class PassThrough : public depz::Stage {
 public:
  std::string name() const override { return "pass_through"; }
  uint32_t streams() const override { return DEPZ_STREAM_RECTIFIED; }
  void prepare(const depz::StageGeometry &g) override {
    std::printf("prepare: canvas %dx%d stereo=%d rectified=%d\n", g.canvas_width, g.canvas_height, g.is_stereo,
                g.is_rectified);
  }
  void process(depz::Frame &frame) override {
    frame.put_image(DEPZ_IMAGE_RECTIFIED_LEFT, frame.image(DEPZ_IMAGE_LEFT));
    frames_++;
  }
  std::string info() const override {
    return "{\"name\": \"pass_through\", \"frames\": " + std::to_string(frames_) + "}";
  }

 private:
  int frames_ = 0;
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
    depz::Source source = depz::make_source(ctx, std::make_unique<Synthetic>(3));
    depz::StageHandle stage = depz::make_stage(std::make_unique<PassThrough>());

    // the stage runs while a stream it adds is on (pull)
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_RECTIFIED;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {&stage}, &cfg);
    pipeline.start();
    for (int i = 0; i < 3; i++) {
      depz::Frame f = pipeline.next(1000);
      depz_image_t rect = f.image(DEPZ_IMAGE_RECTIFIED_LEFT);
      depz_image_t left = f.image(DEPZ_IMAGE_LEFT);
      bool same = rect.width == left.width && rect.height == left.height &&
                  std::memcmp(rect.data, left.data, static_cast<size_t>(left.stride_bytes) * left.height) == 0;
      std::printf("frame %lld: rectified_left %dx%d, the left eye unchanged: %s\n",
                  static_cast<long long>(f.info().frame_number), rect.width, rect.height, same ? "yes" : "no");
      if (!same) {
        std::fflush(stdout);
        return 1;
      }
    }
    std::printf("stage info: %s\n", stage.info().c_str());
    pipeline.stop();
    try {
      pipeline.start();
    } catch (const depz::DepzError &e) {
      std::printf("start after stop: %s (%s)\n", depz::code_name(e.code()), e.what());
    }
    // flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1)
    std::fflush(stdout);
    return 0;
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "failed: %s (%s) %s\n", depz::code_name(e.code()), e.what(), e.details().c_str());
    return 1;
  }
}
