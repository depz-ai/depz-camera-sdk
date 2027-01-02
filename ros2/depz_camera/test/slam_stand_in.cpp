// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// The SDK's SLAM library as the slam test needs it: it counts the source's frames and answers with
// a known walk instead of looking at the pictures. At frame n the camera is n cm ahead of where it
// began and turned n/100 rad to the left; from frame kCorrected on the map has moved the walk
// half a metre to the left (a recognised place). A map file is "map", or "map to look for": the
// camera then finds its place in it at frame kFound. "map in the dark": no depth until frame kLit.
// "map on a slow computer": every other picture is left out until kFast. "map with a dark corner":
// the place is lost from frame kLost to kFoundAgain. Anything else is no map.
#include <depz/slam.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace
{

constexpr int64_t kCorrected = 10, kFound = 20, kLit = 90, kFast = 90;
constexpr int64_t kLost = 30, kFoundAgain = 90;

}  // namespace

struct depz_slam_session
{
  std::mutex m;
  depz_source * source = nullptr;
  std::vector<int64_t> pts_us, time_ns;
  bool looks = false, dark = false, slow = false, corner = false;
};

namespace
{

depz_status on_frame(void * user, depz_frame * frame)
{
  auto & s = *static_cast<depz_slam_session *>(user);
  depz_frame_info_t info{};
  info.struct_size = sizeof info;
  if (const depz_status e = depz_frame_info(frame, &info)) {return e;}
  depz_frame_timing_t timing{};
  timing.struct_size = sizeof timing;
  const bool timed = depz_frame_timing(frame, &timing) == DEPZ_OK;
  std::lock_guard<std::mutex> lock(s.m);
  s.pts_us.push_back(info.pts_us);
  s.time_ns.push_back(timed ? timing.mid_exposure_ns : 1000 * info.pts_us);
  return DEPZ_OK;
}

// camera_from_world of frame n: the inverse of a turn about y (down) by -n/100 and the way
void pose(int64_t n, bool corrected, double * out)
{
  const double a = 0.01 * static_cast<double>(n), c = std::cos(a), s = std::sin(a);
  const double x = corrected ? -0.5 : 0.0, z = 0.01 * static_cast<double>(n);
  const double m[16] = {c, 0, s, -(c * x + s * z), 0, 1, 0, 0, -s, 0, c, s * x - c * z, 0, 0, 0, 1};
  std::copy(m, m + 16, out);
}

int64_t frames(const depz_slam_session & s) {return static_cast<int64_t>(s.pts_us.size());}

bool looking(const depz_slam_session & s) {return s.looks && frames(s) <= kFound;}

}  // namespace

extern "C" {

depz_status depz_slam_session_create(
  depz_source * source, const depz_slam_session_options_t * opt, depz_slam_session ** out)
{
  bool looks = false, dark = false, slow = false, corner = false;
  if (opt && opt->map_path) {
    std::ifstream file(opt->map_path);
    std::string text;
    std::getline(file, text);
    looks = text == "map to look for";
    dark = text == "map in the dark";
    slow = text == "map on a slow computer";
    corner = text == "map with a dark corner";
    if (text != "map" && !looks && !dark && !slow && !corner) {
      depz_error_set(DEPZ_E_INVALID_DATA, "this is no map", nullptr);
      return DEPZ_E_INVALID_DATA;
    }
  }
  auto * const session = new depz_slam_session;
  session->source = source;
  session->looks = looks;
  session->dark = dark;
  session->slow = slow;
  session->corner = corner;
  *out = session;
  int32_t fans_out = 0;
  return depz_source_add_fanout(source, on_frame, session, &fans_out);
}

void depz_slam_session_release(depz_slam_session * session)
{
  if (!session) {return;}
  depz_source_remove_fanout(session->source, on_frame, session);
  delete session;
}

depz_status depz_slam_session_check(const depz_slam_session *) {return DEPZ_OK;}

depz_status depz_slam_session_status(
  const depz_slam_session * session, depz_slam_session_status_t * out)
{
  auto & s = *const_cast<depz_slam_session *>(session);
  std::lock_guard<std::mutex> lock(s.m);
  const int64_t n = frames(s);
  out->pts_us = n ? s.pts_us.back() : -1;
  out->time_ns = n ? s.time_ns.back() : 0;
  out->state = n == 0 ? DEPZ_SLAM_WAITING : looking(s) ? DEPZ_SLAM_LOOKING : DEPZ_SLAM_TRACKING;
  if (n > 0 && s.dark && n <= kLit) {out->state = DEPZ_SLAM_NO_DEPTH;}
  if (s.corner && n > kLost && n <= kFoundAgain) {out->state = DEPZ_SLAM_LOST;}
  out->nearest_m = n ? 0.25 : 0.0;
  pose(std::max<int64_t>(n - 1, 0), n > kCorrected, out->camera_from_world);
  out->path_count = out->frames_taken = n;
  out->frames_skipped = s.slow ? std::min(n, kFast) : 0;
  out->frames_at_start = n ? 3 : 0;
  out->path_version = n > kCorrected ? 1 : 0;
  out->agreed_points = n ? 100 : 0;
  out->map_points_count = n ? 2 : 0;
  out->map_version = n ? 1 : 0;
  out->frame_ms = 1.0;
  return DEPZ_OK;
}

depz_status depz_slam_session_path(
  const depz_slam_session * session, depz_slam_path_kind kind, size_t first, double * poses,
  int64_t * times_ns, size_t cap, size_t * count)
{
  auto & s = *const_cast<depz_slam_session *>(session);
  std::lock_guard<std::mutex> lock(s.m);
  const bool corrected = kind == DEPZ_SLAM_PATH_CORRECTED && frames(s) > kCorrected;
  size_t given = 0;
  for (size_t n = first; n < s.pts_us.size() && given < cap; n++, given++) {
    pose(static_cast<int64_t>(n), corrected, poses + 16 * given);
    if (times_ns) {times_ns[given] = s.time_ns[n];}
  }
  *count = given;
  return DEPZ_OK;
}

// One point 2 m ahead of the start, one 1 m to its right and 1 m down
depz_status depz_slam_session_map_points(
  const depz_slam_session *, float * xyz, size_t cap, size_t * count)
{
  const float points[6] = {0, 0, 2, 1, 1, 0};
  *count = std::min<size_t>(cap, 2);
  std::copy(points, points + 3 * *count, xyz);
  return DEPZ_OK;
}

depz_status depz_slam_session_save_map(depz_slam_session *, const char * path)
{
  std::ofstream file(path);
  file << "map\n";
  file.close();
  if (file) {return DEPZ_OK;}
  depz_error_set(DEPZ_E_IO_ERROR, "the map cannot be written", nullptr);
  return DEPZ_E_IO_ERROR;
}

}  // extern "C"
