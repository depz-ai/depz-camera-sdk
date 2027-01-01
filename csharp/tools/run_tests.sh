#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# The C# binding's tests on Linux or macOS: the .NET SDK (installed into a user folder when
# missing), the native libraries (DEPZ_NATIVE_DIR, or a build of packages/depz-camera-sdk-native
# from this checkout), the C layout probe, the examples, then the xunit tests. Runs on macOS's /bin/bash 3.2
# too: an array that may be empty is expanded as ${a[@]+"${a[@]}"} (set -u), counts compared as numbers.
#   packages/depz-camera-sdk-csharp/tools/run_tests.sh [dotnet test args...]
# DEPZ_NATIVE_DIR: a folder holding libdepz*.so.1 (or .1.dylib) and depz-engines/.
# DEPZ_CLI: the native SDK's depz command (default: the one of the build here), which installs
# the cpu engine pack before the tests.
# DEPZ_DOTNET_DIR: where the .NET SDK is (default ~/.cache/depz-dotnet, installed by
# dotnet-install.sh when it has no 8.0 SDK).
# The conformance runner (ConformanceTests) appends the scenario IDs it asserted to
# $DEPZ_VECTOR_SEEN (default build/csharp/conformance-seen-csharp.txt; emptied first, a given one too); the
# coverage gate (tools/conformance/check_coverage.py, consumer csharp) reads them after the
# tests. DEPZ_CONFORMANCE_GATE=0 leaves the gate out (a filtered run that skips the runner).
set -euo pipefail
here="$(cd "$(dirname "$0")/.." && pwd)"
repo="$(cd "$here/../.." && pwd)"
out="$repo/build/csharp"
mkdir -p "$out"

dotnet_dir="${DEPZ_DOTNET_DIR:-$HOME/.cache/depz-dotnet}"
if ! "$dotnet_dir/dotnet" --list-sdks 2>/dev/null | grep -q '^8\.'; then
  mkdir -p "$dotnet_dir"
  curl -fsSL https://dot.net/v1/dotnet-install.sh -o "$out/dotnet-install.sh"
  bash "$out/dotnet-install.sh" --channel 8.0 --install-dir "$dotnet_dir" --no-path
fi
export DOTNET_ROOT="$dotnet_dir" PATH="$dotnet_dir:$PATH" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
dotnet --version

build="${DEPZ_NATIVE_DIR:-}"
if [ -z "$build" ]; then
  # always (incremental): a build folder left by another checkout must not be tested
  build="${NATIVE_BUILD:-$repo/build/native}"
  make -C "$repo" native NATIVE_BUILD="$build"
fi
# The libraries and the engine plugins alone, in a folder made anew: a given folder may be a whole
# build (4 GB, with an old install folder in it), and each test project and the package copy it.
native="$out/libs"
rm -rf "${out:?}/libs"
mkdir -p "$native/depz-engines"
for lib in depz depz_inference depz_depth; do
  for f in "$build/lib$lib.so.1" "$build/lib$lib.1.dylib"; do
    if [ -e "$f" ]; then cp -L "$f" "$native/"; fi
  done
done
if [ -d "$build/depz-engines" ]; then cp -RL "$build/depz-engines/." "$native/depz-engines/"; fi
ls -la "$native"

# the cpu engine pack (onnx-cpu: onnxruntime) through the native SDK's own CLI, as a user
# installs it (into the shared engines directory, idempotent): EngineOptionsTests then runs the
# reference's onnx-cpu vectors. A pack that cannot be installed fails nothing here: the test's
# line "engines not on this host: ..." names it.
cli="${DEPZ_CLI:-}"
if [ -z "$cli" ] && [ -x "$build/depz" ]; then cli="$build/depz"; fi
if [ -n "$cli" ]; then
  "$cli" engines install cpu --yes || echo "run_tests: WARNING: the cpu engine pack was not installed" >&2
  "$cli" engines list | head -3
else
  echo "run_tests: WARNING: no depz CLI (DEPZ_CLI): the cpu engine pack is not installed" >&2
fi

# the C layout of every struct, as the C compiler sees it
cc -std=c99 -Wall -Wextra -I "$repo/contracts/sdk/include" "$here/tests/Depz.Camera.Sdk.Tests/AbiProbe.g.c" -o "$out/abi_probe"
"$out/abi_probe" > "$out/abi_probe.json"
export DEPZ_ABI_PROBE_JSON="$out/abi_probe.json" DEPZ_REPO="$repo"
# The machine the vectors assume: no NVIDIA GPU (the driver then lists none, to the library, the
# runner and the coverage gate alike). model_support answers by GPU 0's generation.
export CUDA_VISIBLE_DEVICES=""
# No test reaches a site (the repository's conftest.py, the native ctest's environment): the
# calibration web off, the native HTTP client held to this machine - unless DEPZ_TESTS_MAY_STORE=1.
if [ "${DEPZ_TESTS_MAY_STORE:-}" != "1" ]; then
  export DEPZ_CALIBRATION_WEB=off DEPZ_CALIBRATION_CACHE=off DEPZ_CORRECTION_LOCAL_COPY=off DEPZ_CORRECTION_STORE=off DEPZ_TEST_LOOPBACK_ONLY=1
fi

# the library builds for both targets, warnings as errors
dotnet build "$here/src/Depz.Camera.Sdk/Depz.Camera.Sdk.csproj" -c Release

# docs/api.md is what the public sources give now (scripts/gen_api_md.py: regenerate on a change)
python3 -I "$here/scripts/gen_api_md.py" --check

examples="$out/examples"
for e in ListCameras DepthToDisk CustomStage FirstStart; do
  dotnet build "$here/examples/$e/$e.csproj" -c Release -p:DepzNativeDir="$native" -o "$examples/$e"
done
export DEPZ_EXAMPLES_DIR="$examples"

export DEPZ_VECTOR_SEEN="${DEPZ_VECTOR_SEEN:-$out/conformance-seen-csharp.txt}"
: > "$DEPZ_VECTOR_SEEN"    # emptied always (a given file too): stale IDs would hide a missing scenario

# Every xunit run below is watched by the test platform's blame collector: a test host that
# crashes (an abort, a fault in native code) leaves a full dump and the names of the tests that
# were running, a test that hangs past DEPZ_TEST_HANG_TIMEOUT (default 10m) the same, then is
# ended. The files go to a fresh folder under TMPDIR (a gate's own folder), kept only when the
# run failed: the failure's message names the folder and its files. DEPZ_TEST_DUMP_TYPE: full
# (the default; ~0.3 GB on Linux) or mini; macOS: mini by default (a full dump there is ~6 GB).
blame_root="$(mktemp -d "${TMPDIR:-/tmp}/depz-csharp-blame.XXXXXX")"
dump_type=full
[ "$(uname -s)" = Darwin ] && dump_type=mini
dump_type="${DEPZ_TEST_DUMP_TYPE:-$dump_type}"
run_test() {    # <name> <dotnet test arguments...>
  local name="$1" rc=0
  shift
  dotnet test "$@" --blame-crash --blame-crash-dump-type "$dump_type" \
    --blame-hang-timeout "${DEPZ_TEST_HANG_TIMEOUT:-10m}" --blame-hang-dump-type "$dump_type" \
    --results-directory "$blame_root/$name" || rc=$?
  if [ "$rc" = 0 ]; then
    rm -rf "${blame_root:?}/${name:?}"
    return 0
  fi
  echo "run_tests: dotnet test ($name) failed with $rc; the blame files are kept in $blame_root/$name:" >&2
  find "$blame_root/$name" -type f -print >&2 2>/dev/null || true
  return "$rc"
}

# the main run leaves out the stand-in camera's classes (each needs its own process: below)
filter=()
[ "$#" = 0 ] && filter=(--filter "Category!=StandIn&Category!=StoredCorrection&Category!=Exposure")
run_test main "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release -p:DepzNativeDir="$native" \
  --logger "console;verbosity=normal" ${filter[@]+"${filter[@]}"} "$@"

# the stand-in camera's class (StandInCameraTests), in a process started with
# DEPZ_TEST_STAND_IN_CAMERA (TESTS ONLY, the native src/platform/stand_in_camera.hpp): .NET hands
# the native library only the environment the process started with. Its conformance IDs: none.
if [ "$#" = 0 ]; then
  printf '{"recording": "%s", "controls": true}\n' "$repo/contracts/recording/tiny_stereo.mkv" > "$out/stand_in.json"
  DEPZ_TEST_STAND_IN_CAMERA="$out/stand_in.json" DEPZ_TEST_NO_DEVICES=1 DEPZ_VECTOR_SEEN="$out/stand-in-seen.txt" \
    run_test stand-in "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release -p:DepzNativeDir="$native" \
    --no-build --logger "console;verbosity=normal" --filter "Category=StandIn"
fi

# a camera's stored correction without a pipeline (StoredCorrectionTests): the stand-in camera of
# a file the class rewrites per case (its storage controls, base record and flash from
# contracts/recalibration/stored_correction_vectors.json), in a process of its own
if [ "$#" = 0 ]; then
  printf '{"recording": "%s"}\n' "$repo/contracts/recording/tiny_stereo.mkv" > "$out/stored_correction.json"
  DEPZ_TEST_STAND_IN_CAMERA="$out/stored_correction.json" DEPZ_TEST_NO_DEVICES=1 \
    run_test stored-correction "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release \
    -p:DepzNativeDir="$native" --no-build --logger "console;verbosity=normal" --filter "Category=StoredCorrection"
fi

# the settings of the SDK's automatic exposure (ExposureTests): the stand-in camera of a file the
# class rewrites per case, in a process of its own
if [ "$#" = 0 ]; then
  printf '{"recording": "%s"}\n' "$repo/contracts/recording/tiny_stereo.mkv" > "$out/exposure.json"
  DEPZ_TEST_STAND_IN_CAMERA="$out/exposure.json" DEPZ_TEST_NO_DEVICES=1 \
    run_test exposure "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release \
    -p:DepzNativeDir="$native" --no-build --logger "console;verbosity=normal" --filter "Category=Exposure"
fi

# Settings.FromEnv over contracts/settings.json from_env: one process per vector, started with the
# vector's variables only (the base's DEPZ_* variables of the settings removed first), since .NET
# hands native code only the environment the process started with (SettingsVectorProcessTests)
if [ "$#" = 0 ]; then
  python3 -I - "$repo/contracts/settings.json" > "$out/settings-vectors.tsv" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
names = sorted({f["variable"] for f in d["settings"] if f.get("variable")} | {n for c in d["from_env"] for n in c["environ"]})
for c in d["from_env"]:
    # what \t the names to remove \t name=value pairs (NUL-free: the vectors are plain text)
    print("\t".join([c["what"], " ".join(names)] + [f"{k}={v}" for k, v in c["environ"].items()]).replace("\n", "\\n"))
PY
  vector_fail=0 vector_ran=0
  while IFS=$'\t' read -r what drop pairs_rest; do
    args=()
    for n in $drop; do args+=(-u "$n"); done
    IFS=$'\t' read -r -a pairs <<< "$pairs_rest"
    # printf -v, not $(...): a value may end in a newline, which a command substitution drops
    for kv in ${pairs[@]+"${pairs[@]}"}; do [ -n "$kv" ] && { printf -v one '%b' "$kv"; args+=("$one"); }; done
    if ! env ${args[@]+"${args[@]}"} DEPZ_TEST_SETTINGS_VECTOR="$what" DEPZ_VECTOR_SEEN="$out/settings-seen.txt" \
        dotnet test "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release -p:DepzNativeDir="$native" \
        --no-build --logger "console;verbosity=minimal" --filter "Category=SettingsEnv" > "$out/settings-vector.log" 2>&1 </dev/null; then
      echo "run_tests: settings vector failed: $what" >&2; cat "$out/settings-vector.log" >&2; vector_fail=1
    fi
    vector_ran=$((vector_ran + 1))
  done < "$out/settings-vectors.tsv"
  [ "$vector_fail" = 0 ] || exit 1
  # every line of the table ran (stdin closed above: no process may read the table's lines)
  vector_lines=$(($(wc -l < "$out/settings-vectors.tsv")))  # macOS wc pads with spaces
  if [ "$vector_ran" -ne "$vector_lines" ]; then
    echo "run_tests: $vector_ran settings vectors ran of $vector_lines" >&2; exit 1
  fi
  echo "run_tests: the settings vectors passed ($vector_ran processes ran, of $vector_lines vectors)"
fi

# the conformance suite's coverage gate of the consumer csharp: every scenario asserted or excepted
if [ "${DEPZ_CONFORMANCE_GATE:-1}" != 0 ]; then
  python3 -I "$repo/tools/conformance/check_coverage.py" --partial "csharp=$DEPZ_VECTOR_SEEN"
fi

# the package: tools/pack_nupkg.py on an archive in the native release layout (make_dist: bin/, lib/,
# share/doc/depz/) made of the libraries tested above, then its own check of the nupkg (every
# runtime library and licence document at its path, the documents byte for byte)
mkdir -p "$out/pack-smoke"
pack="$(mktemp -d "$out/pack-smoke/run.XXXXXX")"
top="$pack/src/depz-sdk-native-0.0.0-$(uname -m | sed 's/^x86_64$/linux-x86_64/; s/^aarch64$/linux-aarch64/')"
mkdir -p "$top/bin" "$top/lib" "$top/share/doc/depz/third_party/example" "$pack/arch"
printf 'EULA\n' > "$top/share/doc/depz/EULA"; printf 'LICENSE\n' > "$top/share/doc/depz/LICENSE"
printf 'NOTICE\n' > "$top/share/doc/depz/NOTICE"; printf 'models\n' > "$top/share/doc/depz/THIRD_PARTY_NOTICES-models.txt"; printf 'third party\n' > "$top/share/doc/depz/third_party/example/LICENSE"
if [ "$(uname -s)" = Linux ]; then
  # the libraries only: a build folder also holds what its tests made, dist.installed's whole archive too
  cp -RP "$native"/lib*.so* "$top/lib/"
  if [ -d "$native/depz-engines" ]; then cp -RP "$native/depz-engines" "$top/lib/"; fi
  # the command depz-camera: the build's, else (DEPZ_NATIVE_DIR with the libraries alone) an empty stand-in
  if [ -x "$native/depz-camera" ]; then cp "$native/depz-camera" "$top/bin/"; else : > "$top/bin/depz-camera"; chmod +x "$top/bin/depz-camera"; fi
  tar -C "$pack/src" -czf "$pack/arch/$(basename "$top").tar.gz" "$(basename "$top")"
  python3 "$here/tools/pack_nupkg.py" --archives "$pack/arch" --version 0.0.0 --allow-missing --out "$pack/out"
fi

# the blame folder, when every run passed (empty)
rmdir "$blame_root" 2>/dev/null || true
