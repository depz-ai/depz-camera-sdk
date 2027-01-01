// SPDX-License-Identifier: Apache-2.0
//
// The parity harness: the vectors of contracts/ (made by the Python reference)
// run against the native library.
//
//   parity --contracts <contracts dir> [--report <file.json>] [--family <name>]...
//          [--expect-families <a,b,...>] [doctest options]
//
// --family runs only the families named (ctest has one entry per family:
// tests/CMakeLists.txt, each with -tc=families); --expect-families checks that
// those entries name every family (the entry of the other test cases).
//
// Every file of contracts/ (but its *.md) belongs to exactly one family below.
// A file no family claims fails the run: a new vector family has to be taught
// to the harness first. A family whose code is not ported yet is reported
// "not implemented: skipped" with its count of vectors; a family that runs
// reports its passes and failures. Without contracts (--contracts missing or
// absent, e.g. the open repository alone): "contracts not found: skipped".
// The families of closed code run when the build has the closed part (its
// parity plugin: parity.hpp); without it they are reported "closed part
// not in this build: skipped".
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <depz/depth.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "platform/camera_lock.hpp"
#include "parity.hpp"

#ifndef DEPZ_PARITY_CLOSED
#define DEPZ_PARITY_CLOSED 0
#endif

namespace fs = std::filesystem;
using json = nlohmann::json;
using depz::parity::Result;

namespace {

// ---- the families -----------------------------------------------------------------

// What a file of a family holds.
struct FileRule {
  std::string glob;                // relative to contracts/: '*' within a folder, '**' any depth
  std::vector<std::string> count;  // the keys whose arrays / objects are the vectors; empty: an input
};

struct Family {
  std::string name;
  // vectors: parity vectors; data: tables the implementation reads (no vectors);
  // api: the C API itself; not_ported: for a part that is never ported
  std::string kind;
  std::string milestone;  // where it is ported (contracts/sdk/porting.md)
  std::vector<FileRule> files;
  std::function<Result(const fs::path &contracts)> run;  // empty: not implemented yet (or in the closed part)
};

Result run_errors(const fs::path &contracts);
Result run_settings(const fs::path &contracts);
Result run_camera_resolve(const fs::path &contracts);
Result run_camera_lock_keys(const fs::path &contracts);
Result run_usbfs_family(const fs::path &contracts);

const std::vector<Family> &families() {
  static const std::vector<Family> all = {
      {"errors", "vectors", "N0", {{"errors.json", {"codes"}}}, run_errors},
      {"calibration-storage",
       "vectors",
       "N1",
       {{"calibration-storage/test_vectors.json", {"v2"}},
        {"calibration-storage/procedure_vectors.json", {"scenarios"}},
        {"calibration-storage/web_client_vectors.json", {"cases"}},  // the web client (parity.unit)
        {"calibration-storage/web_read_vectors.json", {"cases"}},    // the reads that ask the web, over HTTP
        {"calibration-storage/test_content/**", {}}},
       {}},
      {"lens-models",
       "vectors",
       "N2",
       {{"calibration-storage/projection_vectors.json", {"splined", "fisheye"}},
        {"calibration-storage/opencv_projection_vectors.json", {"cases"}},
        {"calibration-storage/eucm_vectors.json", {"models"}},
        {"calibration-storage/kb4_vectors.json", {"models"}},
        {"calibration-storage/splined_steep_vectors.json", {"eyes"}}},
       depz::parity::run_lens_models},
      {"camera-protocol",
       "vectors",
       "N1",
       {{"camera-protocol/flash_read.json", {"cases", "whitelist"}},
        {"camera-protocol/storage_controls.json", {"cases"}}},
       {}},
      {"camera-models",
       "vectors",
       "N1",
       {{"camera_models.json", {"camera_models"}}, {"usb_pids.json", {"usb_pids"}}},
       depz::parity::run_camera_models},
      {"camera-listing", "vectors", "N7b", {{"cameras/listing.json", {"cases"}}}, depz::parity::run_camera_listing},
      {"camera-family-modes",
       "vectors",
       "N7b",
       {{"cameras/family_modes.json", {"families", "removed", "lookups"}}},
       depz::parity::run_camera_family_modes},
      {"camera-family-controls",
       "vectors",
       "N4c",
       {{"cameras/family_controls.json", {"hosts"}}},
       depz::parity::run_camera_family_controls},
      // cases closed: the calibration read (the open refusals around it: cameras/resolve.hpp);
      // open_failures open: a stream's refused open (open_failures.cpp)
      {"camera-resolve", "vectors", "N7b", {{"cameras/resolve.json", {"cases", "open_failures"}}}, run_camera_resolve},
      {"camera-lock-keys", "vectors", "L-1", {{"sdk/camera_lock_keys.json", {"keys"}}}, run_camera_lock_keys},
      {"settings", "vectors", "N1", {{"settings.json", {"from_env", "inference_from_env"}}}, run_settings},
      // the context's cache root (depz_context_cache_dir; N8a)
      {"cache-dir", "vectors", "N8a", {{"sdk/cache_dir_vectors.json", {"cases"}}}, depz::parity::run_cache_dir},
      // the pipeline metrics' windows (depz_pipeline_metrics: the reference's _RollingCounter, _LatencyRing)
      {"metrics", "vectors", "N3", {{"sdk/metrics_vectors.json", {"cases", "latency_cases"}}},
       depz::parity::run_metrics},
      {"calibration-sdk-json", "vectors", "N2", {{"calibration/sdk_json_vectors.json", {"cases", "refused"}}}, {}},
      // the C ABI's camera catalog and calibration calls (depz_camera_model_*, depz_calibration_*; N8a)
      {"calibration-api",
       "vectors",
       "N8a",
       {{"calibration/api_vectors.json", {"camera_models", "calibrations"}}},
       depz::parity::run_calibration_api},
      {"rectification",
       "vectors",
       "N2",
       {{"rectification/rectification_vectors.json", {"pinhole_stereo", "pinhole_mono", "opencv_reach"}}},
       {}},
      // the view window of the wide-angle calibrations (closed: parity_view.cpp; the C ABI's
      // c_abi section: tests/abi_view.cpp)
      {"view", "vectors", "N2", {{"view/view_vectors.json", {"cases", "c_abi"}},
        {"view/view.json", {}},
        {"view/table_cache_vectors.json", {"table"}}},  // the tables on disk (parity_view.cpp, table_cache)
       {}},
      {"camera-timing",
       "vectors",
       "N2",
       {{"camera-timing/vectors.json",
         {"models", "captures", "synthetic_sync", "synthetic_drift_change", "synthetic_dropped_sample",
          "synthetic_sequence_back", "synthetic_overflow", "synthetic_one_pts", "synthetic_off_headers", "synthetic_frame_records",
          "synthetic_arrival", "synthetic_anti_banding", "synthetic_latch", "synthetic_stale_pts", "synthetic_pair", "exposure", "mains_rows"}},
        {"camera-timing/captures.json", {}},
        {"camera-timing/timing.json", {}},
        // the clock read by command: replayed by the closed part's command_clock_tests.cpp (parity.unit)
        {"camera-timing/command_clock.json", {}},
        {"camera-timing/command_clock_vectors.json", {}},
        {"camera-timing/stamp_rule_vectors.json", {}}},  // stamp_rule_tests.cpp
       depz::parity::run_camera_timing},
      // the time of a point of a frame's picture (closed: the canvases' maps; parity_point_time.cpp)
      {"point-time", "vectors", "N2", {{"point-time/vectors.json", {"raw", "rectified"}}}, {}},
      // the SDK's automatic exposure (closed: parity_auto_exposure.cpp)
      {"auto-exposure",
       "vectors",
       "N2",
       {{"auto-exposure/vectors.json", {"meter", "brightness", "steps", "gains", "loop"}},
        {"auto-exposure/gain_min_vectors.json", {"loop"}},
        {"auto-exposure/auto_exposure.json", {}}},
       {}},
      // the usbfs backend (Linux usbfs, Android usb_fd): the descriptors, probe/commit, payload
      // reassembly, errors and control requests here (platform/uvc_usb); its flash_read by the closed
      // part's runner (the page read; skipped in a build of the open tree alone)
      {"usbfs",
       "vectors",
       "P4",
       {{"usbfs/vectors.json",
         {"camera", "strings", "alt_choice", "alt_settings", "negotiation", "reassembly", "errors", "flash_read",
          "controls", "auto_exposure"}}},
       run_usbfs_family},
      {"frame-block",
       "vectors",
       "0.9.5",
       {{"frame-block/vectors.json", {"pictures", "blocks", "streams", "lights"}},
        {"frame-block/frame_block.json", {}},
        {"frame-block/captures.json", {}}},  // the vectors' inputs
       depz::parity::run_frame_block},
      {"frame-info",
       "vectors",
       "N2",
       {{"frame-info/vectors.json", {"entries", "polls", "newest", "pairing", "live"}}},
       depz::parity::run_frame_info},
      {"recording",
       "vectors",
       "N3",
       {{"recording/vectors.json",
         {"layout", "files", "refused", "json_rule", "correction_rule", "written_times", "pipeline_defaults", "turned_replay", "rerecorded"}},
        {"recording/*.mkv", {}}},
       depz::parity::run_recording},
      // a live camera recorded by the pipeline, one file per case (closed: the camera's base record;
      // parity_live_recording.cpp)
      {"recording-live",
       "vectors",
       "N3",
       {{"recording/live/vectors.json", {"cases"}}, {"recording/live/*.mkv", {}}},
       {}},
      {"recalibration",
       "vectors",
       "N4",
       {{"recalibration/estimator_vectors.json", {"geometries", "fits", "reservoir", "tracker", "status"}},
        {"recalibration/recorded_vectors.json", {"tracker"}},
        {"recalibration/matcher_vectors.json", {"cases"}},
        {"recalibration/matcher/*.jpg", {}}},
       {}},
      {"view-thumbnail",
       "vectors",
       "N3",
       {{"imaging/view_thumbnail.json", {"cases"}}},
       depz::parity::run_view_thumbnail},
      // FrameSource.decode_to_gray: the recalibration's decode (open: OpenCV calls)
      {"decode-gray",
       "vectors",
       "N3",
       {{"imaging/decode_gray.json", {"payloads", "cases", "nothing", "refused"}}},
       depz::parity::run_decode_gray},
      // macOS's NV12 frames (the MJPEG the system decoded): decode, the recorder's JPEG, the trim
      {"decode-nv12",
       "vectors",
       "N3",
       {{"imaging/decode_nv12.json", {"payloads", "cases", "trimmed", "nothing", "refused"}}},
       depz::parity::run_decode_nv12},
      // which JPEGs came whole (a camera can cut the end off one): the others are dropped and counted
      {"jpeg-end", "vectors", "N3", {{"imaging/jpeg_end.json", {"cases"}}}, depz::parity::run_jpeg_end},
      {"start-pictures",
       "vectors",
       "N3",
       {{"first-frames/vectors.json", {"longest_look", "pictures", "streams"}}, {"first-frames/strip_vectors.json", {"pieces", "streams", "openings", "pictures"}},
        // what the vectors were made of: in strip_vectors.json with it
        {"first-frames/packed_pair/*.bin", {}}, {"first-frames/recorded/*.png", {}}},
       depz::parity::run_start_pictures},
      // the region of interest's planning (depz_plan_region; closed, owner 2026-12-02)
      {"region",
       "vectors",
       "N6",
       {{"region/region_cases.json", {"groups", "whole_frame"}}, {"region/region_status.json", {}}},
       {}},
      // the depth region changed while the pipeline runs (depz_pipeline_set_roi / _clear_roi against
      // DepthStage.set_region on a replay; closed: parity_region_runtime.cpp)
      {"region-runtime", "vectors", "N6", {{"region/region_runtime.json", {"packets"}}}, {}},
      // bad inputs to the public API and the DepzError code each gives: the language bindings
      // run the table (calls of their own API), not the C harness
      {"error-cases", "vectors", "N7", {{"sdk/error_cases.json", {"cases"}}}, {}},
      // the conformance suite (contracts/sdk/conformance/README.md): public-API scenarios that the
      // reference and every binding run through their own runner (tools/conformance/check_coverage.py
      // gates their coverage), not the C harness; its manifest and coverage exceptions with it
      {"conformance",
       "vectors",
       "N7",
       {{"sdk/conformance/MANIFEST.json", {}},
        {"sdk/conformance/COVERAGE_EXCEPTIONS.json", {}},
        {"sdk/conformance/calibration.json", {"scenarios"}},
        {"sdk/conformance/errors.json", {"scenarios"}},
        {"sdk/conformance/golden.json", {"scenarios"}},
        {"sdk/conformance/model_support.json", {"scenarios"}},
        {"sdk/conformance/pipeline_config.json", {"scenarios"}},
        {"sdk/conformance/recording.json", {"scenarios"}}},
       {}},
      {"pipeline-description",
       "vectors",
       "N3",
       {{"sdk/pipeline_description_vectors.json", {"valid", "invalid"}}, {"sdk/pipeline_description.schema.json", {}}},
       {}},
      // the coercion of a control's value (ControlOwner._coerce); the UVC rows are the camera
      // controls' data (n/4c)
      {"controls", "vectors", "N4c", {{"controls.json", {"controls", "coercion", "public_writes"}}}, depz::parity::run_controls},
      {"classical-depth",
       "vectors",
       "N6a",
       {{"imaging/classical_depth.json", {"controls", "matchers", "disparity_offset", "left_right"}}},
       depz::parity::run_classical_depth},
      // the model catalog: list_models() against depz_model_count / _at / _variant_at (open data)
      {"model-catalog", "vectors", "N5", {{"model-catalog/vectors.json", {"list_models"}}}, depz::parity::run_model_catalog},
      // depz_engine_parse_slug against parse_engine_slug (open)
      {"engine-slugs", "vectors", "N5", {{"model-support/engine_slugs.json", {"cases"}}}, depz::parity::run_engine_slugs},
      // depz_inference_engine_info / depz_engine_session_running_info against engine_info() (closed: the
      // catalog's models and the plugins; the engine cases run in their engine's family too)
      {"engine-info", "vectors", "N5", {{"engine-info/vectors.json", {"groups"}}}, {}},
      // EngineInfo.runtime_version's form against the reference's runtime_version_form (open: the
      // loader; checked by unit_engines.cpp, which reads these vectors)
      {"runtime-version", "vectors", "N5", {{"engines/runtime_version_vectors.json", {"cases"}}}, {}},
      // the progress events and their printed text (open: base/progress; checked by unit_progress.cpp)
      {"progress", "vectors", "N5", {{"sdk/progress_vectors.json", {"cases"}}}, {}},
      // the placement guarantee's rules against the reference's engines.placement (closed:
      // engines/placement.hpp; checked by the private tree's placement_tests.cpp)
      {"engine-placement", "vectors", "N5", {{"engines/placement/vectors.json", {"cases"}}}, {}},
      // the engines, engine level: the onnx plugin against the reference's OnnxEngine (closed: the plugin)
      {"engines-onnx-cpu",
       "vectors",
       "N5",
       {{"engines/onnx_cpu/vectors.json", {"outputs"}},
        {"engines/onnx_cpu/*.f32", {}},
        {"engines/onnx_cpu/model.onnx", {}}},
       {}},
      // the onnx plugin's CoreML provider on a model CoreML runs whole, against the reference's
      // onnx-cpu output (closed: the plugin; onnx-cpu everywhere, onnx-coreml on a Mac)
      {"engines-onnx-coreml",
       "vectors",
       "N5",
       {{"engines/onnx_coreml/vectors.json", {"outputs"}},
        {"engines/onnx_coreml/*.f32", {}},
        {"engines/onnx_coreml/model.onnx", {}}},
       {}},
      // the neural depth models' pre- and postprocessing, bit for bit (closed: the models' maths; N6b)
      {"stage-failure", "vectors", "N6", {{"sdk/stage_failure_vectors.json", {"cases"}}},
       depz::parity::run_stage_failure},
      // the pipeline's photo mode (request_photo, wait_photo, the control photo_mode) on a replay
      {"photo", "vectors", "N7", {{"sdk/photo_vectors.json", {"cases"}}}, depz::parity::run_photo},
      // what the reference's InferenceRoi / PipelineConfig refuse, depz_pipeline_create refuses alike
      {"pipeline-config", "vectors", "N7", {{"sdk/pipeline_config_vectors.json", {"roi", "no_frames_after_s", "engine_stall_after_s", "config", "depth_stage"}}},
       depz::parity::run_pipeline_config},
      // the pipeline's canvas and the delivered images' intrinsics (pipeline.md rule 2) on a replay
      {"canvas", "vectors", "N6", {{"sdk/canvas_vectors.json", {"cases"}}}, depz::parity::run_canvas},
      // the calibration each frame of a replay carries (depz_frame_calibration; Python: FramePacket.calibration), a snapshot
      // (replays recording/live/live_calibration.mkv, which the family recording-live owns)
      {"frame-calibration", "vectors", "N6", {{"sdk/frame_calibration_vectors.json", {"frames", "after_control"}}},
       depz::parity::run_frame_calibration},
      // the user's calibration and correction on a pipeline (set_calibration / apply_correction) on replays
      {"pipeline-corrections", "vectors", "N6", {{"sdk/pipeline_correction_vectors.json", {"cases"}}},
       depz::parity::run_pipeline_corrections},
      {"filters", "vectors", "N6", {{"filters/vectors.json", {"filters", "controls", "runs"}}}, depz::parity::run_filters},
      // the reliability filter's range edge on a pipeline: the depth stage's disparity ceiling (the
      // model's max_disparity_px + the shift) on replays (filters_ceiling.cpp)
      {"filters-ceiling", "vectors", "N6", {{"filters/ceiling_vectors.json", {"cases"}}},
       depz::parity::run_filters_ceiling},
      // the depth stage's map step (depth/depth_maps.hpp): the maps each requested-streams
      // combination gives and the filters' domain order, on an analytic canvas
      {"postprocess", "vectors", "N6", {{"filters/postprocess.json", {"geometry", "chain", "cases"}}},
       depz::parity::run_postprocess},
      // a monocular model's depth-scale fit (depth/scale_fit.hpp: depz_depth_stage_fit_scale's) against the
      // reference's scale_fit (open)
      {"scale-fit", "vectors", "N6", {{"neural-depth/scale_fit_vectors.json", {"cases"}}}, depz::parity::run_scale_fit},
      {"neural-depth",
       "vectors",
       "N6",
       {{"neural-depth/vectors.json", {"recipes", "preprocess", "postprocess", "left_right", "coercions"}}},
       {}},
      // the neural depth models end to end on the onnx-cpu engine (closed; N6b)
      {"neural-depth-onnx-cpu",
       "vectors",
       "N6",
       {{"neural-depth/onnx_cpu/vectors.json", {"runs"}},
        {"neural-depth/onnx_cpu/*.f32", {}},
        {"neural-depth/onnx_cpu/*.onnx", {}}},
       {}},
      // the inference's controls through the pipeline's DEPZ_SCOPE_INFERENCE (depz_controls_*), on the
      // catalog's models (closed): the declarations, the coercion, the output (n/inference-controls).
      // No files of its own: it reads those of classical-depth, neural-depth and neural-depth-onnx-cpu.
      {"inference-controls", "vectors", "N6", {}, {}},
      // the openvino plugin against the reference's OpenVINOEngine, per device (closed: the plugin)
      {"engines-openvino",
       "vectors",
       "N5",
       {{"engines/openvino/vectors.json", {"runs"}}, {"engines/openvino/*.f32", {}}, {"engines/openvino/model.*", {}}},
       {}},
      // an output whose shape the run gives (depz_engine_session_run_outputs) against the reference's
      // checked_output, on onnx-cpu and openvino-CPU (closed: the plugins; engines.api runs them)
      {"engines-dynamic-output",
       "vectors",
       "N5",
       {{"engines/dynamic_output/vectors.json", {"runs"}},
        {"engines/dynamic_output/*.f32", {}},
        {"engines/dynamic_output/model.onnx", {}}},
       {}},
      // depz_model_support (TensorRT also per GPU arch), the engine rule without an engine (the
      // reference's engine choice on its simulated hosts), the sizes an engine runs and the files a request downloads; the engine
      // caches and the default model per board (N8c) (closed: the model base)
      {"model-support",
       "vectors",
       "N5",
       {{"model-support/vectors.json",
         {"choice", "support", "support_gpu", "support_host_runtime", "support_gpu_model", "input_size_support", "regions", "files",
          "files_os_unoffered", "file_table", "reasons"}},
        {"model-support/cache_vectors.json", {"status", "clear", "default_model"}}},
       {}},
      // the onnx plugin's CUDA provider against the reference's OnnxEngine on CUDA (closed; N5b)
      {"engines-onnx-cuda",
       "vectors",
       "N5",
       {{"engines/onnx_cuda/vectors.json", {"outputs"}},
        {"engines/onnx_cuda/*.f32", {}},
        {"engines/onnx_cuda/model.onnx", {}}},
       {}},
      // the tensorrt plugin against the reference's TensorRTEngine, FP32 and FP16 (closed; N5b)
      {"engines-tensorrt",
       "vectors",
       "N5",
       {{"engines/tensorrt/vectors.json", {"models"}},
        {"engines/tensorrt/build_failure.json", {"cases"}},  // tensorrt_rules_tests.cpp (no GPU)
        {"engines/tensorrt/*.f32", {}},
        {"engines/tensorrt/*.onnx", {}}},
       {}},
      // the rknn plugin against Rockchip's own runtime on an RK3588's NPU (closed: the plugin)
      {"engines-rknn-npu",
       "vectors",
       "N5",
       {{"engines/rknn_npu/vectors.json", {"outputs"}},
        {"engines/rknn_npu/*.f32", {}},
        {"engines/rknn_npu/*.rknn", {}},
        {"engines/rknn_npu/model*.json", {}}},
       {}},
      // the litert plugin against the reference's LiteRtEngine on an RK3588's Mali GPU, a 32-bit and a
      // mixed-precision file (closed: the plugin)
      {"engines-litert-gpu",
       "vectors",
       "N5",
       {{"engines/litert_gpu/vectors.json", {"outputs"}},
        {"engines/litert_gpu/*.f32", {}},
        {"engines/litert_gpu/mixed_vectors.json", {"outputs"}},
        {"engines/litert_gpu/model.tflite", {}},
        {"engines/litert_gpu/model.json", {}},
        {"engines/litert_gpu/mixed.litertparts", {}},
        {"engines/litert_gpu/mixed.json", {}},
        {"engines/litert_gpu/parts_cases.json", {}}},  // the reader's cases: model_support_tests.cpp
       {}},
      // the mnn plugin against the reference's MnnEngine, on the reference's conversion (closed: the plugin)
      {"engines-mnn",
       "vectors",
       "N5",
       {{"engines/mnn/vectors.json", {"sets"}},
        {"engines/mnn/*.f32", {}},
        {"engines/mnn/model.onnx", {}},
        {"engines/mnn/model.mnn", {}}},
       {}},
      // the reference's pipeline end to end on recordings (closed: parity_golden.cpp)
      {"golden",
       "vectors",
       "N6",
       {{"golden/manifest.json", {"cases"}}, {"golden/*.npz", {}}, {"golden/*.mkv", {}}},
       {}},
      // Pipeline.info() of the reference (model, variant, engine, input size, before and after
      // start): the client Python binding's test_pipeline_info and the C# PipelineInfoTests check
      // it through depz_pipeline_info (pending_why)
      {"pipeline-info", "vectors", "N5", {{"sdk/pipeline_info_vectors.json", {"cases"}}}, {}},
      // "Reset correction" of the reference (Recalibration.reset_correction): per mode, persist and
      // web_copy what the camera's controls and the web copy hold after it and after restarts, and a
      // recording's refusal. The live cases need a camera's correction store, which a test build
      // stages through the closed part's seams: checked by ctests, not this harness (pending_why)
      {"recalibration-reset", "vectors", "N4", {{"recalibration/reset_vectors.json", {"live"}}}, {}},
      // A camera's stored correction without a pipeline (stored_correction / camera_calibration /
      // clear_correction): the camera's correction store staged through the closed part's seams and
      // the stand-in camera; checked by the ctest abi.recalibration-hooks, not this harness
      {"recalibration-stored-correction", "vectors", "N4",
       {{"recalibration/stored_correction_vectors.json", {"cases", "clear"}}}, {}},
      {"data",
       "data",
       "N1-N5",
       {{"cameras.json", {}},
        {"models.json", {}},
        {"models/*.json", {}},
        // the upstream licence texts of the models (notices.json; the About / Licences screen and
        // THIRD_PARTY_NOTICES-models.txt): text, no vectors
        {"models/licences/*.txt", {}},
        // the boards' identity and recalibration profile (sp2: system_info; no vectors yet)
        {"boards.json", {}},
        {"calibration/lens_models.json", {}},
        {"calibration/sdk_json.schema.json", {}},
        {"sdk/records.schema.json", {}},
        {"sdk/public_surface.json", {}},
        // the client SDK's coverage map (tools/client_coverage.py): a planning table, no vectors
        {"sdk/client_coverage.json", {}},
        // the language parity matrix (tools/language_parity.py) and its name map: a planning table, no vectors
        {"sdk/language_parity.json", {}},
        {"sdk/language_parity_names.json", {}},
        // real-camera runs per language (tools/live_scenario/record.py): a record of runs, no vectors
        {"sdk/live_results.json", {}},
        // the client Python SDK's signatures (the binding's test)
        {"sdk/public_signatures.json", {}},
        {"sdk/progress.json", {}},  // the words of the progress events
        // the log records (c_api.md section 7, "Logs"): the replay scenario is the ctest abi.recording
        {"sdk/log_events.json", {}},
        // the recalibration's vocabulary (states, grades, reasons): no vectors yet (N4)
        {"recalibration/status.json", {}},
        // the reference's Python API as the client Python binding's tests check it (get_inference's
        // classes, Recalibration.samples() on a replay): no native runner
        {"model-catalog/inference_classes.json", {}},
        {"recalibration/replay_samples.json", {}},
        // RecalibrationConfig's defaults: checked by the reference's and the ports' own tests
        {"recalibration/config_defaults.json", {}}},
       {}},
      {"c-api", "api", "N0", {{"sdk/include/**", {}}, {"sdk/examples/**", {}}, {"sdk/bindings/**", {}}}, {}},
      {"not-ported",
       "not_ported",
       "-",
       {{"flasher/**", {}},
        {"production/**", {}},
        {"viewer/**", {}},
        {"installer/**", {}},
        {"programs/**", {}},
        {"calibration/acceptance.json", {}},
        // the table of every link to depz.ai in the repository (scripts/check_site_links.py)
        {"site_links.json", {}},
        // where every file here comes from (tools/contracts/frozen.py)
        {"origins.json", {}},
        {"REFERENCE_ENV.json", {}}},
       {}},
  };
  return all;
}

// ---- globs ---------------------------------------------------------------------

bool glob_match(const char *p, const char *s) {
  if (*p == '\0') return *s == '\0';
  if (p[0] == '*' && p[1] == '*') {
    const char *rest = p + 2;
    if (*rest == '/') rest++;
    for (const char *t = s;; t++) {
      if (glob_match(rest, t)) return true;
      if (*t == '\0') return false;
    }
  }
  if (*p == '*') {
    for (const char *t = s;; t++) {
      if (glob_match(p + 1, t)) return true;
      if (*t == '\0' || *t == '/') return false;
    }
  }
  return *s != '\0' && *p == *s && glob_match(p + 1, s + 1);
}

std::vector<std::string> contract_files(const fs::path &root) {
  std::vector<std::string> out;
  for (const auto &e : fs::recursive_directory_iterator(root)) {
    if (!e.is_regular_file()) continue;
    std::string rel = fs::relative(e.path(), root).generic_string();
    if (rel.size() >= 3 && rel.compare(rel.size() - 3, 3, ".md") == 0) continue;
    out.push_back(rel);
  }
  std::sort(out.begin(), out.end());
  return out;
}

json load(const fs::path &p) {
  std::ifstream in(p);
  return json::parse(in);
}

// ---- the families that run ----------------------------------------------------

// errors.json: every code's value and name are the library's status and depz_status_name,
// and an error set without a message has the code's meaning (DepzError(code)), its details {}.
Result run_errors(const fs::path &contracts) {
  Result r;
  const json errors = load(contracts / "errors.json");
  for (const auto &c : errors.at("codes")) {
    const std::string code = c.at("code");
    const int value = c.at("value");
    const std::string meaning = c.at("meaning");
    const std::string name = depz_status_name(value);
    depz_error_set(value, nullptr, nullptr);
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    char details[64] = {};
    size_t needed = 0;
    depz_last_error_details(details, sizeof details, &needed);
    depz_error_set(DEPZ_OK, nullptr, nullptr);
    // The message array holds 255 bytes: a longer meaning is cut at a character boundary.
    const std::string got = e.message;
    if (name != code) {
      r.failed++;
      r.failures.push_back(code + ": depz_status_name(" + std::to_string(value) + ") = " + name);
    } else if (e.code != value || got.empty() || meaning.compare(0, got.size(), got) != 0 ||
               (meaning.size() < sizeof e.message && got != meaning) || std::string(details) != "{}") {
      r.failed++;
      r.failures.push_back(code + ": an error without a message reads \"" + got + "\", details " + details);
    } else {
      r.passed++;
    }
  }
  return r;
}

// settings.json from_env: Settings.from_env of each environment is depz_config_init and
// depz_config_from_env with exactly those DEPZ_* variables set (the others unset); and
// inference_from_env: the same of InferenceSettings and depz_inference_config_t.
Result run_settings(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "settings.json");
  std::vector<std::string> variables;
  for (const char *section : {"settings", "inference_settings"})
    for (const auto &f : doc.at(section))
      if (!f.at("variable").is_null()) variables.push_back(f.at("variable"));
  auto set_env = [](const std::string &k, const std::string *v) {
#if defined(_WIN32)
    _putenv_s(k.c_str(), v ? v->c_str() : "");
#else
    if (v) setenv(k.c_str(), v->c_str(), 1);
    else unsetenv(k.c_str());
#endif
  };
  // The base fields the C API does not have ("c": false; none today): left out of
  // the comparison; a vector that sets their variable is the reference's alone.
  std::vector<std::string> python_only_fields, python_only_variables;
  for (const auto &f : doc.at("settings"))
    if (f.contains("c") && !f.at("c").get<bool>()) {
      python_only_fields.push_back(f.at("field"));
      if (!f.at("variable").is_null()) python_only_variables.push_back(f.at("variable"));
    }
  // and what a vector sets that is no field's any more (a removed variable is refused)
  for (const char *group : {"from_env", "inference_from_env"})
    for (const auto &vec : doc.at(group))
      for (const auto &[k, v] : vec.at("environ").items())
        if (std::find(variables.begin(), variables.end(), k) == variables.end()) variables.push_back(k);
  std::map<std::string, std::string> saved;
  for (const std::string &k : variables)
    if (const char *v = std::getenv(k.c_str())) saved[k] = v;
  for (const auto &vec : doc.at("from_env")) {
    const std::string what = vec.at("what");
    bool python_only = false;
    for (const std::string &k : python_only_variables) python_only = python_only || vec.at("environ").contains(k);
    if (python_only) {
      r.skipped++;
      r.skipped_why = "a setting the C API does not have ('c': false)";
      continue;
    }
#if defined(_WIN32)
    // Windows has no empty environment variable: _putenv_s(k, "") removes it, as Python's
    // os.environ[k] = "" does there. A vector of an empty value cannot be set up.
    bool has_empty = false;
    for (const auto &[k, v] : vec.at("environ").items()) has_empty = has_empty || v.get<std::string>().empty();
    if (has_empty) {
      r.skipped++;
      r.skipped_why = "Windows: an empty variable is an unset one";
      continue;
    }
#endif
    for (const std::string &k : variables) set_env(k, nullptr);
    for (const auto &[k, v] : vec.at("environ").items()) {
      const std::string value = v;
      set_env(k, &value);
    }
    depz_config_t cfg;
    depz_config_init(&cfg);
    const depz_status s = depz_config_from_env(&cfg);
    std::string why;
    if (!vec.at("error").is_null()) {
      if (std::string(depz_status_name(s)) != vec.at("error").get<std::string>())
        why = std::string("status ") + depz_status_name(s) + ", the reference refuses it";
    } else if (s != DEPZ_OK) {
      why = std::string("status ") + depz_status_name(s);
    } else {
      // The reference's rknn_runtime is not a context's here: the engine loader reads
      // DEPZ_RKNN_RUNTIME for the process (N5b; c_api.md section 7).
      json want = vec.at("settings");
      want.erase("rknn_runtime");
      for (const std::string &f : python_only_fields) want.erase(f);
      // the C forms of the reference's fields (c_api.md section 7)
      const std::string url = cfg.calibration_web_url ? cfg.calibration_web_url : "https://depz.ai";
      const bool store = cfg.correction_store != DEPZ_SWITCH_OFF;
      const char *modes[] = {nullptr, "off", "manual", "continuous"};
      const char *mode = cfg.recalibration >= 0 && cfg.recalibration <= 3 ? modes[cfg.recalibration] : "?";
      json held = json::array();
      const std::pair<uint32_t, const char *> terms[] = {
          {DEPZ_TERM_PITCH, "pitch"}, {DEPZ_TERM_ROLL, "roll"}, {DEPZ_TERM_TY, "ty"}, {DEPZ_TERM_YAW, "yaw"}};
      for (const auto &[bit, term] : terms)
        if (cfg.recalibration_held_terms & bit) held.push_back(term);
      auto text_or_null = [](const char *t) { return t ? json(t) : json(nullptr); };
      const json got = {{"cache_dir", text_or_null(cfg.cache_dir)},
                        {"data_dir", text_or_null(cfg.data_dir)},
                        {"calibration_web", cfg.calibration_web != DEPZ_SWITCH_OFF},
                        {"calibration_web_url", url},
                        {"calibration_web_timeout_s", cfg.calibration_web_timeout_s},
                        {"calibration_cache", cfg.calibration_cache != DEPZ_SWITCH_OFF},
                        {"correction_local_copy", cfg.correction_local_copy != DEPZ_SWITCH_OFF},
                        {"correction_store", store},
                        {"recalibration", mode ? json(mode) : json(nullptr)},
                        {"recalibration_held_terms", held},
                        {"linux_backend", cfg.linux_backend == DEPZ_LINUX_BACKEND_USBFS ? "usbfs" : "v4l2"},
                        {"camera_clock", cfg.camera_clock == DEPZ_SWITCH_DEFAULT ? json(nullptr)
                                                                                 : json(cfg.camera_clock == DEPZ_SWITCH_ON)},
                        {"progress", std::vector<const char *>{"auto", "off", "plain", "json"}.at(static_cast<size_t>(cfg.progress))}};
      if (got != want) why = "got " + got.dump() + ", the reference " + want.dump();
    }
    if (why.empty()) {
      r.passed++;
    } else {
      r.failed++;
      r.failures.push_back(what + ": " + why);
    }
  }
  // inference_from_env: InferenceSettings.from_env is depz_inference_config_init and
  // depz_inference_config_from_env; compared on the fields with a C form ("c": true).
  for (const auto &vec : doc.at("inference_from_env")) {
    const std::string what = vec.at("what");
    for (const std::string &k : variables) set_env(k, nullptr);
    for (const auto &[k, v] : vec.at("environ").items()) {
      const std::string value = v;
      set_env(k, &value);
    }
    depz_inference_config_t cfg;
    depz_inference_config_init(&cfg);
    const depz_status s = depz_inference_config_from_env(&cfg);
    std::string why;
    if (!vec.at("error").is_null()) {
      if (std::string(depz_status_name(s)) != vec.at("error").get<std::string>())
        why = std::string("status ") + depz_status_name(s) + ", the reference refuses it";
    } else if (s != DEPZ_OK) {
      why = std::string("status ") + depz_status_name(s);
    } else {
      json want = json::object(), got = json::object();
      for (const auto &f : doc.at("inference_settings")) {
        if (!f.at("c").get<bool>()) continue;
        const std::string field = f.at("field");
        want[field] = vec.at("settings").at(field);
      }
      got["tensorrt_opt_level"] = cfg.tensorrt_opt_level;
      got["model_index"] = cfg.model_index ? json(cfg.model_index) : json(nullptr);
      if (got != want) why = "got " + got.dump() + ", the reference " + want.dump();
    }
    if (why.empty()) {
      r.passed++;
    } else {
      r.failed++;
      r.failures.push_back("inference: " + what + ": " + why);
    }
  }
  for (const std::string &k : variables) set_env(k, saved.count(k) ? &saved[k] : nullptr);
  return r;
}

// The runners the closed part gives (parity.hpp); empty in a build of the open tree alone.
const std::map<std::string, depz::parity::Runner> &closed_runners() {
  static const std::map<std::string, depz::parity::Runner> all = [] {
    std::map<std::string, depz::parity::Runner> m;
#if DEPZ_PARITY_CLOSED
    depz_private_parity_runners(m);
#endif
    return m;
  }();
  return all;
}

// camera-resolve: its open_failures here, its cases by the closed part's runner (the
// calibration read; skipped in a build of the open tree alone).
Result run_camera_resolve(const fs::path &contracts) {
  const json doc = depz::parity::load(contracts / "cameras" / "resolve.json");
  Result r;
  depz::parity::run_open_failures(doc, r);
  const auto closed = closed_runners().find("camera-resolve");
  if (closed == closed_runners().end()) {
    r.skipped += doc.at("cases").size();
    r.notes.push_back("cases: closed part not in this build: skipped (the calibration read)");
    return r;
  }
  const Result c = closed->second(contracts);
  r.passed += c.passed;
  r.failed += c.failed;
  r.not_ported += c.not_ported;
  r.skipped += c.skipped;
  r.failures.insert(r.failures.end(), c.failures.begin(), c.failures.end());
  r.notes.insert(r.notes.end(), c.notes.begin(), c.notes.end());
  for (const auto &[q, e] : c.max_error) r.max_error[q] = std::max(r.max_error[q], e);
  return r;
}

// usbfs: the UVC layer here (parity/usbfs.cpp), the flash read by the closed part's runner.
Result run_usbfs_family(const fs::path &contracts) {
  Result r = depz::parity::run_usbfs(contracts);
  const auto closed = closed_runners().find("usbfs");
  if (closed == closed_runners().end()) {
    r.skipped += 1;
    r.notes.push_back("flash_read: closed part not in this build: skipped (the page read)");
    return r;
  }
  const Result c = closed->second(contracts);
  r.passed += c.passed;
  r.failed += c.failed;
  r.skipped += c.skipped;
  r.failures.insert(r.failures.end(), c.failures.begin(), c.failures.end());
  r.notes.insert(r.notes.end(), c.notes.begin(), c.notes.end());
  return r;
}

// camera-lock-keys: the key of a camera's write lock (platform/camera_lock.hpp; the
// reference's depz_camera_metadata_codec._camlock.port_key) for every port / serial of the vectors.
Result run_camera_lock_keys(const fs::path &contracts) {
  const json doc = depz::parity::load(contracts / "sdk" / "camera_lock_keys.json");
  Result r;
  for (const json &c : doc.at("keys")) {
    std::optional<std::string> port;
    if (c.at("port").is_string()) port = c.at("port").get<std::string>();
    const std::string serial = c.contains("serial") ? c.at("serial").get<std::string>() : "";
    const std::optional<std::string> got = depz::platform::camera_lock_key(port, serial);
    if (got && *got == c.at("key").get<std::string>()) {
      r.passed++;
    } else {
      r.failed++;
      r.failures.push_back(c.at("os").get<std::string>() + " " + c.at("note").get<std::string>() + ": " +
                           got.value_or("(none)") + " != " + c.at("key").get<std::string>());
    }
  }
  return r;
}

// The vectors families with no runner in this harness, and where their vectors ARE checked
// against this library: their status names it ("compared elsewhere: skipped (<where>)"). A family
// without an entry here is a real gap ("not implemented: skipped"), which run_parity.py fails on.
std::string pending_why(const std::string &name) {
  if (name == "pipeline-info")
    return "compared through depz_pipeline_info by the client's test_pipeline_info.py (make test-pybind) and the bindings";
  if (name == "conformance") return "compared by the ctests abi.conformance and abi.conformance.cpp and the bindings' runners";
  if (name == "recalibration-reset")
    return "compared by the ctests abi.recalibration-hooks (the live cases, through the closed part's store "
           "seams) and abi.recording (a recording's refusal)";
  if (name == "recalibration-stored-correction")
    return "compared by the ctest abi.recalibration-hooks (the closed part's store seams and the stand-in "
           "camera) and the bindings' stand-in camera tests";
  if (name == "error-cases")
    return "compared by the client's test_client_surface.py (make test-pybind; tools/sdk_error_cases.py) and the "
           "bindings";
  if (name == "pipeline-description")
    return "the description is the client's vendored reference Python (pipeline/description.py): "
           "compared by test_pipeline_description.py on the client (make test-pybind)";
  if (name == "engine-placement") return "compared by the closed part's placement_tests.cpp (parity.unit)";
  if (name == "progress") return "compared by unit_progress.cpp (on the library's internals)";
  if (name == "runtime-version") return "compared by unit_engines.cpp (the engine loader's runtime_version form; Linux)";
  return "";
}

// The families whose code is closed: without the closed part they cannot run.
bool closed_family(const std::string &name) {
  static const std::vector<std::string> names = {"calibration-storage", "camera-protocol", "camera-resolve", "calibration-sdk-json",
                                                 "rectification", "point-time", "region", "recalibration", "recording-live",
                                                 "engines-onnx-cpu", "engines-openvino",
                                                 "engines-onnx-cuda", "engines-onnx-coreml",
                                                 "engines-rknn-npu", "engines-litert-gpu", "engines-tensorrt",
                                                 "engines-mnn", "engines-dynamic-output", "model-support", "engine-info",
                                                 "view", "engine-placement",
                                                 "neural-depth", "neural-depth-onnx-cpu",
                                                 "inference-controls", "golden", "region-runtime"};
  return std::find(names.begin(), names.end(), name) != names.end();
}

// ---- the run ---------------------------------------------------------------------

fs::path g_contracts;
std::string g_report;
std::set<std::string> g_only;                 // --family: only these run (empty: all)
std::optional<std::vector<std::string>> g_expect;  // --expect-families
json g_out = json::object();

struct FamilyReport {
  std::string name, kind, milestone, status;
  size_t files = 0, vectors = 0, passed = 0, failed = 0, skipped = 0;
  std::vector<std::string> paths;
  size_t not_ported = 0;
  std::vector<std::string> notes;
  std::string skipped_why;
  std::map<std::string, double> max_error;
  double seconds = 0.0;  // the family's run
};
std::vector<FamilyReport> g_families;
std::vector<std::string> g_unknown, g_ambiguous;

void write_report(const std::string &state) {
  json fams = json::array();
  for (const auto &f : g_families)
    fams.push_back({{"name", f.name}, {"kind", f.kind}, {"milestone", f.milestone}, {"status", f.status},
                    {"files", f.files}, {"vectors", f.vectors}, {"passed", f.passed}, {"failed", f.failed},
                    {"skipped", f.skipped}, {"max_error", f.max_error}, {"paths", f.paths},
                    {"not_ported", f.not_ported}, {"notes", f.notes}, {"skipped_why", f.skipped_why},
                    {"seconds", f.seconds}});
  json out = {{"contracts", g_contracts.generic_string()}, {"state", state}, {"families", fams},
              {"unknown", g_unknown}, {"ambiguous", g_ambiguous}};
  if (!g_report.empty()) std::ofstream(g_report) << out.dump(1) << "\n";
}

void print_table() {
  std::printf("\n%-22s %-10s %-6s %6s %8s  %s\n", "family", "kind", "port", "files", "vectors", "status");
  for (const auto &f : g_families) {
    std::printf("%-22s %-10s %-6s %6zu %8zu  %s\n", f.name.c_str(), f.kind.c_str(), f.milestone.c_str(), f.files,
                f.vectors, f.status.c_str());
    for (const auto &[q, e] : f.max_error) std::printf("%-22s   max error %-28s %.3g\n", "", q.c_str(), e);
  }
  for (const auto &u : g_unknown) std::printf("UNKNOWN (no family): %s\n", u.c_str());
  for (const auto &a : g_ambiguous) std::printf("AMBIGUOUS (two families): %s\n", a.c_str());
}

}  // namespace

TEST_CASE("every file of contracts/ belongs to one family") {
  for (const std::string &rel : contract_files(g_contracts)) {
    int matches = 0;
    for (const Family &f : families())
      for (const FileRule &r : f.files)
        if (glob_match(r.glob.c_str(), rel.c_str())) {
          matches++;
          break;
        }
    if (matches == 0) g_unknown.push_back(rel);
    if (matches > 1) g_ambiguous.push_back(rel);
  }
  INFO("teach the harness the new files (tests/parity/parity.cpp, families())");
  CHECK(g_unknown.empty());
  CHECK(g_ambiguous.empty());
}

TEST_CASE("the ctest entries name every family") {
  if (!g_expect) return;  // run without --expect-families
  std::set<std::string> named(g_expect->begin(), g_expect->end()), all;
  for (const Family &f : families()) all.insert(f.name);
  for (const std::string &n : all) {
    INFO("tests/CMakeLists.txt's DEPZ_PARITY_FAMILIES lacks " << n);
    CHECK(named.count(n) == 1);
  }
  for (const std::string &n : named) {
    INFO("tests/CMakeLists.txt's DEPZ_PARITY_FAMILIES names " << n << ", which is no family");
    CHECK(all.count(n) == 1);
  }
}

TEST_CASE("families") {
  const std::vector<std::string> files = contract_files(g_contracts);
  for (const std::string &n : g_only) {
    INFO("--family " << n << ": no such family");
    CHECK(std::any_of(families().begin(), families().end(), [&](const Family &f) { return f.name == n; }));
  }
  for (const Family &f : families()) {
    if (!g_only.empty() && g_only.count(f.name) == 0) continue;
    const auto t0 = std::chrono::steady_clock::now();
    FamilyReport rep{f.name, f.kind, f.milestone, "", 0, 0, 0, 0, 0, {}, 0, {}, "", {}};
    for (const FileRule &rule : f.files) {
      size_t found = 0;
      for (const std::string &rel : files) {
        if (!glob_match(rule.glob.c_str(), rel.c_str())) continue;
        found++;
        rep.files++;
        rep.paths.push_back(rel);
        if (rule.count.empty()) continue;
        json j = load(g_contracts / rel);
        for (const std::string &key : rule.count) {
          INFO(rel << ": the vector key '" << key << "' (the format changed? update the harness)");
          REQUIRE(j.contains(key));
          REQUIRE((j[key].is_array() || j[key].is_object()));
          rep.vectors += j[key].size();
        }
      }
      INFO(f.name << ": no file matches " << rule.glob << " (moved or renamed? update the harness)");
      CHECK(found > 0);
    }
    if (f.kind == "not_ported") {
      rep.status = "not ported (Python only)";
    } else if (f.kind == "api") {
      rep.status = "the headers (checked by the build and tests/check_exports)";
    } else if (f.kind == "data") {
      rep.status = "data: not read yet";
    } else if (!f.run && closed_runners().count(f.name) == 0) {
      rep.status = closed_family(f.name) && !DEPZ_PARITY_CLOSED ? "closed part not in this build: skipped"
                   : pending_why(f.name).empty()                 ? "not implemented: skipped"
                                                                 : "compared elsewhere: skipped";
      if (!pending_why(f.name).empty()) rep.status += " (" + pending_why(f.name) + ")";
      if (closed_family(f.name) && !DEPZ_PARITY_CLOSED) rep.skipped = rep.vectors;
    } else {
      Result r = f.run ? f.run(g_contracts) : closed_runners().at(f.name)(g_contracts);
      rep.passed = r.passed;
      rep.failed = r.failed;
      rep.not_ported = r.not_ported;
      rep.notes = r.notes;
      rep.skipped = r.skipped;
      rep.skipped_why = r.skipped_why;
      if (r.skipped && rep.skipped_why.empty()) {
        for (const std::string &n : r.notes)
          if (n.find("skipped") != std::string::npos || n.find("not compared") != std::string::npos ||
              n.find("not usable") != std::string::npos)
            rep.skipped_why += (rep.skipped_why.empty() ? "" : "; ") + n;
        if (rep.skipped_why.empty()) rep.skipped_why = "see the report's notes";
      }
      rep.max_error = r.max_error;
      rep.status = "passed " + std::to_string(r.passed) + ", failed " + std::to_string(r.failed);
      if (r.not_ported) rep.status += ", not ported " + std::to_string(r.not_ported);
      if (r.skipped) rep.status += ", skipped " + std::to_string(r.skipped) + " (" + rep.skipped_why + ")";
      for (const auto &msg : r.failures) ADD_FAIL_CHECK_AT(__FILE__, __LINE__, std::string(f.name + ": " + msg));
      CHECK(r.failed == 0);
    }
    rep.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    g_families.push_back(rep);
  }
}

constexpr int kSkipped = 77;  // ctest: SKIP_RETURN_CODE

int main(int argc, char **argv) {
  std::vector<char *> rest;
  rest.push_back(argv[0]);
  const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
  std::string contracts = env ? env : "";
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--contracts" && i + 1 < argc) {
      contracts = argv[++i];
    } else if (a == "--report" && i + 1 < argc) {
      g_report = argv[++i];
    } else if (a == "--family" && i + 1 < argc) {
      g_only.insert(argv[++i]);
    } else if (a == "--expect-families" && i + 1 < argc) {
      g_expect.emplace();
      std::string list = argv[++i];
      for (size_t at = 0; at <= list.size();) {
        const size_t end = std::min(list.find_first_of(",;", at), list.size());
        if (end > at) g_expect->push_back(list.substr(at, end - at));
        at = end + 1;
      }
    } else {
      rest.push_back(argv[i]);
    }
  }
  if (contracts.empty() || !fs::exists(fs::path(contracts) / "errors.json")) {
    std::printf("contracts not found: skipped (%s)\n", contracts.empty() ? "no --contracts" : contracts.c_str());
    g_contracts = contracts;
    write_report("contracts not found: skipped");
    return g_only.empty() ? 0 : kSkipped;  // the whole report (run_parity.py) says it itself
  }
  g_contracts = fs::canonical(contracts);
  doctest::Context ctx;
  ctx.applyCommandLine(static_cast<int>(rest.size()), rest.data());
  const int rc = ctx.run();
  print_table();
  write_report(rc == 0 ? "passed" : "failed");
  // one family asked for (its ctest entry) that this harness does not run, or of which this host
  // could compare nothing (an engine that is not there): skipped, not passed
  if (rc == 0 && g_only.size() == 1)
    for (const FamilyReport &f : g_families)
      if (f.status.rfind("not implemented: skipped", 0) == 0 ||
          f.status.rfind("compared elsewhere: skipped", 0) == 0 ||
          (f.kind == "vectors" && f.passed == 0 && f.failed == 0 && f.skipped > 0) ||
          f.status.rfind("closed part not in this build: skipped", 0) == 0)
        return kSkipped;
  return rc;
}
