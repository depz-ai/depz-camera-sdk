#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# The C# binding's tests on Linux or macOS: the .NET SDK (installed into a user folder when
# missing), the native libraries (DEPZ_NATIVE_DIR, or a build of packages/depz-camera-sdk-native
# from this checkout), the C layout probe, the examples, then the xunit tests.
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

native="${DEPZ_NATIVE_DIR:-}"
if [ -z "$native" ]; then
  # always (incremental): a build folder left by another checkout must not be tested
  build="${NATIVE_BUILD:-$repo/build/native}"
  make -C "$repo" native NATIVE_BUILD="$build"
  native="$out/native"
  mkdir -p "$native/depz-engines"
  for lib in depz depz_inference depz_depth; do
    for f in "$build/lib$lib.so.1" "$build/lib$lib.1.dylib"; do
      [ -e "$f" ] && cp -L "$f" "$native/"
    done
  done
  if [ -d "$build/depz-engines" ]; then cp -RL "$build/depz-engines/." "$native/depz-engines/"; fi
fi
ls -la "$native"

# the cpu engine pack (onnx-cpu: onnxruntime) through the native SDK's own CLI, as a user
# installs it (into the shared engines directory, idempotent): EngineOptionsTests then runs the
# reference's onnx-cpu vectors. A pack that cannot be installed fails nothing here: the test's
# line "engines not on this host: ..." names it.
cli="${DEPZ_CLI:-}"
if [ -z "$cli" ] && [ -n "${build:-}" ] && [ -x "$build/depz" ]; then cli="$build/depz"; fi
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
# No test reaches a site (the repository's conftest.py, the native ctest's environment): the
# calibration web off, the native HTTP client held to this machine - unless DEPZ_TESTS_MAY_STORE=1.
if [ "${DEPZ_TESTS_MAY_STORE:-}" != "1" ]; then
  export DEPZ_CALIBRATION_API=off DEPZ_CORRECTION_STORE=off DEPZ_TEST_LOOPBACK_ONLY=1
fi

# the library builds for both targets, warnings as errors
dotnet build "$here/src/Depz.Camera.Sdk/Depz.Camera.Sdk.csproj" -c Release

examples="$out/examples"
for e in ListCameras DepthToDisk CustomStage; do
  dotnet build "$here/examples/$e/$e.csproj" -c Release -p:DepzNativeDir="$native" -o "$examples/$e"
done
export DEPZ_EXAMPLES_DIR="$examples"

export DEPZ_VECTOR_SEEN="${DEPZ_VECTOR_SEEN:-$out/conformance-seen-csharp.txt}"
: > "$DEPZ_VECTOR_SEEN"    # emptied always (a given file too): stale IDs would hide a missing scenario

dotnet test "$here/tests/Depz.Camera.Sdk.Tests/Depz.Camera.Sdk.Tests.csproj" -c Release -p:DepzNativeDir="$native" \
  --logger "console;verbosity=normal" "$@"

# the conformance suite's coverage gate of the consumer csharp: every scenario asserted or excepted
if [ "${DEPZ_CONFORMANCE_GATE:-1}" != 0 ]; then
  python3 -I "$repo/tools/conformance/check_coverage.py" --partial "csharp=$DEPZ_VECTOR_SEEN"
fi

# the package: tools/pack_nupkg.py on an archive in the native release layout (make_dist: lib/,
# share/doc/depz/) made of the libraries tested above, then its own check of the nupkg (every
# runtime library and licence document at its path, the documents byte for byte)
mkdir -p "$out/pack-smoke"
pack="$(mktemp -d "$out/pack-smoke/run.XXXXXX")"
top="$pack/src/depz-sdk-native-0.0.0-$(uname -m | sed 's/^x86_64$/linux-x86_64/; s/^aarch64$/linux-aarch64/')"
mkdir -p "$top/lib" "$top/share/doc/depz/third_party/example" "$pack/arch"
cp -R "$native/." "$top/lib/"
printf 'EULA\n' > "$top/share/doc/depz/EULA"; printf 'LICENSE\n' > "$top/share/doc/depz/LICENSE"
printf 'NOTICE\n' > "$top/share/doc/depz/NOTICE"; printf 'third party\n' > "$top/share/doc/depz/third_party/example/LICENSE"
if [ "$(uname -s)" = Linux ]; then
  tar -C "$pack/src" -czf "$pack/arch/$(basename "$top").tar.gz" "$(basename "$top")"
  python3 "$here/tools/pack_nupkg.py" --archives "$pack/arch" --version 0.0.0 --allow-missing --out "$pack/out"
fi
