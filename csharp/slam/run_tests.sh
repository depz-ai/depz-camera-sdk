#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# The tests of the optional SLAM package against the real libdepz_slam. Linux, macOS, Windows x64
# and ARM64 (Git Bash with MSVC's environment).
#   packages/depz-camera-sdk-csharp/slam/run_tests.sh [dotnet test args...]
# DEPZ_NATIVE_DIR: a build folder of the native SDK with SLAM (default: build/native-slam, built here with
# DEPZ_WITH_SLAM=ON); on Windows a folder with all the DLLs side by side, always given.
# DEPZ_DOTNET_DIR: the .NET 8 SDK (default ~/.cache/depz-dotnet; ../tools/run_tests.sh installs it).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../../.." && pwd)"
win=; case "$(uname -s)" in MINGW*|MSYS*) win=1; here="$(cygpath -m "$here")"; repo="$(cygpath -m "$repo")" ;; esac
out="$repo/build/csharp/slam"
mkdir -p "$out"
export DOTNET_ROOT="${DEPZ_DOTNET_DIR:-$HOME/.cache/depz-dotnet}"
export PATH="$DOTNET_ROOT:$PATH" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1

build="${DEPZ_NATIVE_DIR:-}"
if [ -z "$build" ]; then
  build="$repo/build/native-slam"
  cmake -S "$repo/packages/depz-camera-sdk-native" -B "$build" -DDEPZ_WITH_SLAM=ON
  cmake --build "$build" -j "${NATIVE_JOBS:-4}"
fi
# the SDK's libraries alone, then the same with libdepz_slam: a program without the SLAM library is tested too
rm -rf "${out:?}/sdk" "${out:?}/all"
mkdir -p "$out/sdk/depz-engines" "$out/all"
for lib in depz depz_inference depz_depth; do
  for f in "$build/lib$lib.so.1" "$build/lib$lib.1.dylib"; do
    if [ -e "$f" ]; then cp -L "$f" "$out/sdk/"; fi
  done
done
if [ -n "$win" ]; then find "$build" -maxdepth 1 -name '*.dll' ! -name 'depz_slam*' -exec cp {} "$out/sdk/" \;; fi
cp -RL "$out/sdk/." "$out/all/"
found=""
for f in "$build/private/slam" "$build"; do
  for n in libdepz_slam.so.0 libdepz_slam.0.dylib depz_slam.dll; do
    if [ -z "$found" ] && [ -e "$f/$n" ]; then cp -L "$f/$n" "$out/all/"; found=1; fi
  done
done
[ -n "$found" ] || { echo "run_tests: no libdepz_slam in $build (DEPZ_WITH_SLAM=ON)" >&2; exit 2; }

inc=(-I "$repo/contracts/sdk/include" -I "$repo/packages/depz-camera-sdk-native/slam/include")
if [ -n "$win" ]; then (cd "$out" && cl -nologo -W4 "${inc[@]}" "$here/tests/Depz.Camera.Sdk.Slam.Tests/SlamAbiProbe.g.c" -Fe:abi_probe.exe)
else cc -std=c99 -Wall -Wextra "${inc[@]}" "$here/tests/Depz.Camera.Sdk.Slam.Tests/SlamAbiProbe.g.c" -o "$out/abi_probe"; fi
"$out/abi_probe" > "$out/abi_probe.json"
export DEPZ_SLAM_ABI_PROBE_JSON="$out/abi_probe.json" DEPZ_REPO="$repo" DEPZ_TEST_NO_DEVICES=1
export DEPZ_CALIBRATION_WEB=off DEPZ_CALIBRATION_CACHE=off DEPZ_CORRECTION_LOCAL_COPY=off DEPZ_CORRECTION_STORE=off DEPZ_TEST_LOOPBACK_ONLY=1

dotnet build "$here/src/Depz.Camera.Sdk.Slam/Depz.Camera.Sdk.Slam.csproj" -c Release
dotnet build "$here/examples/Walk/Walk.csproj" -c Release -p:DepzNativeDir="$out/all" -o "$out/walk"
dotnet build "$here/tests/LeftRunning/LeftRunning.csproj" -c Release -p:DepzNativeDir="$out/all" -o "$out/left-running"
rm -rf "${out:?}/walk-without"
cp -R "$out/walk" "$out/walk-without"
rm -f "$out/walk-without/"libdepz_slam.* "$out/walk-without/depz_slam.dll"
export DEPZ_SLAM_EXAMPLE_DIR="$out/walk" DEPZ_SLAM_EXAMPLE_WITHOUT_DIR="$out/walk-without" DEPZ_SLAM_LEFT_RUNNING_DIR="$out/left-running"
dotnet test "$here/tests/Depz.Camera.Sdk.Slam.Tests/Depz.Camera.Sdk.Slam.Tests.csproj" -c Release -p:DepzNativeDir="$out/all" \
  --logger "console;verbosity=normal" --blame-hang-timeout 5m "$@"
