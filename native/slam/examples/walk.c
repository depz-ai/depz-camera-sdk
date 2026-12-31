/* SPDX-License-Identifier: Apache-2.0 */
/* The path of a camera through a recording, frame by frame, and the map of the place into a file (C99).
 * The answer does not depend on the computer's speed.
 *
 *   walk <recording.mkv> <map file>
 *
 * With a camera, or a recording at its own pace, the source hands its frames over by itself: no feed, only
 * depz_slam_session_status as often as the program likes, beside a pipeline on the same source or alone. */
#include <depz/slam.h>
#include <stdio.h>

static depz_status walk(depz_source *source, depz_slam_session *slam, const char *map) {
  depz_slam_session_status_t now = {0};
  depz_frame *frame = NULL;
  depz_status status = depz_source_open(source);
  now.struct_size = sizeof now;
  while (status == DEPZ_OK && (status = depz_source_grab(source, -1, &frame)) == DEPZ_OK) {
    status = depz_slam_session_feed(slam, frame);
    depz_frame_release(frame);
    if (status == DEPZ_OK) status = depz_slam_session_status(slam, &now);
    if (status == DEPZ_OK && now.state == DEPZ_SLAM_TRACKING) { /* the camera is at -R^T t */
      const double *p = now.camera_from_world;
      printf("%.3f s: %.3f %.3f %.3f m\n", (double)now.pts_us / 1e6, -(p[0] * p[3] + p[4] * p[7] + p[8] * p[11]),
             -(p[1] * p[3] + p[5] * p[7] + p[9] * p[11]), -(p[2] * p[3] + p[6] * p[7] + p[10] * p[11]));
    }
  }
  if (status != DEPZ_E_END_OF_STREAM) return status;
  if ((status = depz_slam_session_stop(slam)) != DEPZ_OK) return status;
  if ((status = depz_slam_session_status(slam, &now)) != DEPZ_OK) return status;
  printf("%lld poses, %lld points in the map, %lld frames skipped\n", (long long)now.path_count,
         (long long)now.map_points_count, (long long)now.frames_skipped);
  return depz_slam_session_save_map(slam, map);
}

int main(int argc, char **argv) {
  depz_config_t settings;
  depz_replay_options_t replay;
  depz_context *ctx = NULL;
  depz_source *source = NULL;
  depz_slam_session *slam = NULL;
  depz_status status;
  if (argc != 3) {
    fprintf(stderr, "usage: walk <recording.mkv> <map file>\n");
    return 2;
  }
  depz_config_init(&settings);
  depz_replay_options_init(&replay);
  replay.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  status = depz_config_from_env(&settings);
  if (status == DEPZ_OK) status = depz_context_create(&settings, &ctx);
  if (status == DEPZ_OK) status = depz_source_create_recording(ctx, argv[1], &replay, &source);
  if (status == DEPZ_OK) status = depz_slam_session_create(source, NULL, &slam);
  if (status == DEPZ_OK) status = walk(source, slam, argv[2]);
  if (status != DEPZ_OK) {
    depz_error_t e = {0};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    fprintf(stderr, "%s: %s\n", depz_status_name(status), e.message);
  }
  depz_slam_session_release(slam);
  depz_source_release(source);
  depz_context_release(ctx);
  return status == DEPZ_OK ? 0 : 1;
}
