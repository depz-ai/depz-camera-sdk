// SPDX-License-Identifier: Apache-2.0
//
// The schema of DEPZ recordings (contracts/recording/FORMAT.md, schema 6): the
// table of tags, tracks and keys the writer and the reader share, the JSON of the
// metadata, and the refusal of other schemas. Python:
// depz_camera_sdk.sources.recording_schema (RECORDING_SCHEMA, RecordingTrack,
// RecordingAttachment, _TAGS, _TRACK_KEYS, recording_json, _check_recording_schema,
// RecordingInfo, RecordedCamera).
//
// Internal: never installed.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace depz::recording {

using ojson = nlohmann::ordered_json;

inline constexpr int kSchema = 6;
inline constexpr int kMigratedSchemas[] = {3};
inline constexpr std::string_view kSchemaTag = "RECORDING_SCHEMA_VERSION";
inline constexpr std::string_view kCameraAttachment = "camera.json";

// The tracks, in the order the writer declares them (RecordingTrack).
inline constexpr std::array<std::string_view, 7> kTracks = {
    "calibration", "recalibration", "camera_controls", "pipeline", "frame_timing", "stats", "recording"};
enum Track : size_t { calibration = 0, recalibration, camera_controls, pipeline, frame_timing, stats, recording_track };

inline constexpr std::array<std::string_view, 9> kTags = {
    "RECORDING_SCHEMA_VERSION", "CAPTURE_MODE", "CLOCK_DOMAIN", "TIMING_CLOCK_DOMAIN", "T0_HOST_NS",
    "T0_UTC_NS", "SDK_VERSION", "TIMING_MODEL", "MIGRATED_FROM_SCHEMA"};
inline constexpr std::array<std::string_view, 9> kCameraKeys = {
    "serial", "name", "firmware", "calibration_number", "calibration_scheme",
    "calibration_crc", "calibration_source", "base_calibration", "stored_correction"};
inline constexpr std::array<std::string_view, 4> kCorrectionKeys = {"pitch", "roll", "yaw", "ty"};
inline constexpr std::array<std::string_view, 4> kEventKeys = {"kind", "before_px", "after_px", "correction"};
// Optional (FORMAT.md 4.5): "rows" (written since 2026-12-04; without it 0), "gain" (since 0.7.0; none).
inline constexpr std::array<std::string_view, 10> kTimingFields = {
    "exposure_start_ns", "exposure_end_ns", "exposure_ns", "row_time_ns",
    "timestamp_uncertainty_ns", "exposure_uncertainty_ns", "utc_offset_ns", "time_source", "rows", "gain"};
inline constexpr std::array<std::string_view, 9> kDeviceFields = {
    "sequence", "buffer_ns", "headers", "complete", "pts", "first_data_stc", "eof_stc", "sync_stc", "sync_host_ns"};
inline constexpr std::array<std::string_view, 4> kRecordFields = {"frame", "counter", "exposure_lines",
                                                                  "frame_length_lines"};
inline constexpr std::array<std::string_view, 5> kStatsFields = {
    "frames_captured", "frames_lost", "packets_without_time", "writer_dropped", "metadata_dropped"};
inline constexpr std::array<std::string_view, 3> kCalibrationCauses = {"start", "recalibration", "user"};

// The keys of each track's packet (FORMAT.md section 4; camera_controls: any control name).
const std::map<std::string, std::vector<std::string>> &track_keys();

// The UTF-8 JSON of a recording's metadata (Python's recording_json): json.dumps with
// ensure_ascii, a float that is not finite written null; compact (",", ":") for a
// track's packet, indent 2 for camera.json. Floats are Python's repr.
std::string recording_json(const ojson &value, int indent = -1);

// The schema of a file's tags: the RECORDING_SCHEMA_VERSION tag as Python's int(),
// none without one or when it is not a number.
std::optional<int64_t> schema_of(const std::map<std::string, std::string> &tags);

// Throws DepzError recording_needs_migration (schema 3) or recording_unsupported
// (any other schema than 6, or none), details {"path", "schema"}.
void check_schema(const std::map<std::string, std::string> &tags, const std::string &path);

// Python's int(text) of a tag (sign, surrounding whitespace, '_' between digits); none
// when it does not read.
std::optional<int64_t> python_int(std::string_view text);

// A number of the camera record as Python's int(value); none for a value that is none, absent or
// no number (Python: recording_schema._int_or_none).
std::optional<int64_t> int_or_none(const ojson *v);

// The tags and camera record of a recording (Python: RecordingInfo, RecordedCamera).
struct RecordedCamera {
  std::string serial, name;
  std::optional<int64_t> firmware, calibration_number, calibration_scheme;
  std::optional<std::string> calibration_crc, calibration_source;
  std::optional<ojson> base_calibration;     // an object, or none
  std::optional<std::array<double, 4>> stored_correction;  // pitch, roll, yaw, ty
};

struct RecordingInfo {
  int64_t schema = 0;
  std::optional<std::string> capture_mode;
  std::string clock_domain = "unknown";
  std::optional<std::string> timing_clock_domain;
  int64_t t0_host_ns = 0, t0_utc_ns = 0;
  std::optional<std::string> sdk_version, timing_model;
  std::optional<int64_t> migrated_from_schema;
  std::optional<RecordedCamera> camera;
};

// From the tags and the camera.json bytes (none: no attachment).
RecordingInfo recording_info(const std::map<std::string, std::string> &tags,
                             const std::optional<std::string> &camera_json);

// A correction as a recording holds it (FORMAT.md 4.1; Python recording_schema._recorded_correction):
// an object whose terms present are JSON numbers, a term left out 0. Anything else (not an
// object; a term null, a text, a bool, ...) is no correction: nullopt, never a failure.
std::optional<std::array<double, 4>> recorded_correction(const ojson &doc);

}  // namespace depz::recording
