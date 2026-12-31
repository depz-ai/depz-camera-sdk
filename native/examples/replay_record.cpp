// SPDX-License-Identifier: Apache-2.0
//
// A recording replayed through a pipeline, and recorded again (C++,
// depz/depz.hpp): every frame of the file through the pipeline's own worker,
// the copy written by the SDK from the frame where the recording starts
// (contracts/recording/FORMAT.md, schema 6). Python: MkvSource(path,
// replay_mode="every_frame") under a Pipeline, then
// pipeline.recording.start(path) / stop().
//
// It prints the recalibration mode in force: a recording's default is off, DEPZ_RECALIBRATION
// chooses another (the settings from the environment, as in every example).
//
//   replay_record <recording.mkv> <copy.mkv>
#include <depz/depz.hpp>

#include <cstdio>

static const char *mode_name(depz_recal_mode m) {
  switch (m) {
    case DEPZ_RECAL_OFF: return "off";
    case DEPZ_RECAL_MANUAL: return "manual";
    case DEPZ_RECAL_CONTINUOUS: return "continuous";
    default: return "auto";
  }
}

int main(int argc, char **argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: replay_record <recording.mkv> <copy.mkv>\n");
    return 2;
  }
  try {
    // The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_WEB,
    // ...) as Python and C# take them: a NULL config ignores the environment.
    depz_config_t settings;
    depz_config_init(&settings);
    if (const depz_status s = depz_config_from_env(&settings)) throw depz::DepzError::last(s);
    depz::Context ctx = depz::Context::create(&settings);
    depz::ReplayOptions opt = depz::replay_options();
    opt.replay_mode = DEPZ_REPLAY_EVERY_FRAME;  // none dropped
    opt.pace_playback = DEPZ_SWITCH_OFF;         // as fast as it decodes
    depz::Source source = depz::mkv_source(ctx, argv[1], &opt);

    depz::PipelineConfig cfg = depz::pipeline_config();
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;  // the worker waits for this loop
    cfg.max_output_queue = 1;  // and reads little ahead: a recording can only start after the pipeline
    cfg.streams = DEPZ_STREAM_RAW;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {}, &cfg);
    pipeline.start();
    try {
      std::printf("recalibration %s\n", mode_name(pipeline.recalibration().status().mode));
    } catch (const depz::DepzError &e) {  // a build without the closed part
      std::printf("recalibration %s\n", depz::code_name(e.code()));
    }
    pipeline.recording().start(argv[2]);
    const depz_source_info_t si = source.info();
    std::printf("%s %s: %dx%d, stereo %d\n", si.name, si.serial, si.width, si.height, si.is_stereo);
    int frames = 0;
    while (true) {
      try {
        depz::Frame f = pipeline.next(10000);  // ms; the first frame waits for the maps, on a slow computer for seconds
        frames++;
      } catch (const depz::DepzError &e) {
        if (e.code() == depz::ErrorCode::END_OF_STREAM) break;  // the end of the recording (the pipeline still runs)
        throw;
      }
    }
    depz_recording_result_t r = pipeline.recording().stop();
    pipeline.stop();
    std::printf("replayed %d frames; the copy holds %lld frames, %lld bytes, %.3f s\n", frames,
                static_cast<long long>(r.frames), static_cast<long long>(r.bytes), r.duration_s);
    // flush before exit: on Windows a pipe-captured stdout can be lost at process exit
    std::fflush(stdout);
    return r.frames > 0 && !r.has_error ? 0 : 1;
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "failed: %s (%s) %s\n", depz::code_name(e.code()), e.what(), e.details().c_str());
    return 1;
  }
}
