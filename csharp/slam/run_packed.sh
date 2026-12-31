#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# The packed packages, as a user gets them: Depz.Camera.Sdk and Depz.Camera.Sdk.Slam are packed, installed from a
# local folder into a new project, and its program (examples/Walk) runs a recording.
# Linux, macOS and Windows x64 and ARM64 (Git Bash).
#   packages/depz-camera-sdk-csharp/slam/run_packed.sh <version> <native archives> <SLAM natives>
# <native archives>: a folder with depz-sdk-native-<version>-<platform>.*; <SLAM natives>: what scripts/slam_natives.py
# wrote (--out). DEPZ_DOTNET_DIR: the .NET 8 SDK (default ~/.cache/depz-dotnet). Only build/csharp/packed is written.
set -euo pipefail
version="${1:?version}"; archives="$(cd "${2:?native archives}" && (pwd -W 2>/dev/null || pwd))"; natives="$(cd "${3:?SLAM natives}" && (pwd -W 2>/dev/null || pwd))"
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../../.." && pwd)"
win=; case "$(uname -s)" in MINGW*|MSYS*) win=1; here="$(cygpath -m "$here")"; repo="$(cygpath -m "$repo")" ;; esac
PY="$(command -v python3 2>/dev/null || command -v python)"
out="$repo/build/csharp/packed"
export DOTNET_ROOT="${DEPZ_DOTNET_DIR:-$HOME/.cache/depz-dotnet}"
export PATH="$DOTNET_ROOT:$PATH" DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
rm -rf "${out:?}"
mkdir -p "$out/feed" "$out/app"
"$PY" "$here/../tools/pack_nupkg.py" --archives "$archives" --version "$version" --allow-missing --out "$out/feed"
"$PY" "$here/pack_nupkg.py" --natives "$natives" --version "$version" --out "$out/feed"

export NUGET_PACKAGES="$out/packages"       # not the user's cache: a package of the same version there would win
cp "$here/examples/Walk/Program.cs" "$out/app/"
cat > "$out/app/nuget.config" <<XML
<configuration>
  <packageSources><clear /><add key="local" value="$out/feed" /><add key="nuget.org" value="https://api.nuget.org/v3/index.json" /></packageSources>
</configuration>
XML
echo '<Project />' | tee "$out/app/Directory.Build.props" > "$out/app/Directory.Build.targets"   # none of the repository's
cat > "$out/app/App.csproj" <<XML
<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net8.0</TargetFramework><Nullable>enable</Nullable></PropertyGroup>
  <ItemGroup><PackageReference Include="Depz.Camera.Sdk.Slam" Version="[$(ls "$out/feed" | sed -n 's/^Depz\.Camera\.Sdk\.Slam\.\(.*\)\.nupkg$/\1/p')]" /></ItemGroup>
</Project>
XML
dotnet build "$out/app/App.csproj" -c Release -o "$out/bin"
export DEPZ_CALIBRATION_WEB=off DEPZ_CALIBRATION_CACHE=off DEPZ_CORRECTION_LOCAL_COPY=off DEPZ_CORRECTION_STORE=off
cd "$out"
said="$(env -u DEPZ_LIB_DIR -u LD_LIBRARY_PATH "$out/bin/App" "$repo/tests/fixtures/sample_stereo.mkv" "$out/walk.map")"
echo "$said"
case "$said" in *" 24 poses, "*) [ -s "$out/walk.map" ] && echo "PACKED csharp $version: ok" ;; *) exit 1 ;; esac
