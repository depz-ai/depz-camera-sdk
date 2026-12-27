#!/usr/bin/env bash
# Inside the check image (Containerfile.check): colcon build and colcon test of both ROS packages against the SDK, from the monorepo
# mounted read-only at /repo, the SDK at /sdk, the logs to /out. Called by scripts/check_ros2.sh.
#   JOBS   the build's and the tests' parallelism (default: nproc)
set -uo pipefail
set +u; . "/opt/ros/$ROS_DISTRO/setup.bash"; set -u
JOBS=${JOBS:-$(nproc)}
export AMENT_CPPCHECK_ALLOW_SLOW_VERSIONS=1 CMAKE_BUILD_PARALLEL_LEVEL=$JOBS MAKEFLAGS=-j$JOBS
mkdir -p /ws && cd /ws
colcon build --base-paths /repo/packages/depz-camera-ros2 --parallel-workers "$JOBS" --event-handlers console_direct+ \
    --cmake-args -Ddepz_DIR=/sdk/lib/cmake/depz -DDEPZ_CAMERA_WERROR=ON -DCMAKE_BUILD_TYPE=Release > /out/build.log 2>&1 \
    || { echo "colcon build failed (/out/build.log)"; tail -30 /out/build.log; exit 1; }
colcon test --base-paths /repo/packages/depz-camera-ros2 --parallel-workers "$JOBS" --event-handlers console_direct+ > /out/test.log 2>&1
colcon test-result --verbose > /out/test-result.log 2>&1; rc=$?
tail -3 /out/test-result.log
((rc == 0)) || { echo "colcon test failed (/out/test-result.log)"; grep -E "^(FAIL|ERROR)|failure|error" /out/test-result.log | head -30; exit 1; }
