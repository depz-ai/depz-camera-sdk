#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Prepares and checks this computer for DEPZ cameras: sh depz-camera.sh check
case "$(uname -s)-$(uname -m)" in
  Linux-x86_64) rid=linux-x64 ;;
  Linux-aarch64) rid=linux-arm64 ;;
  Darwin-arm64) rid=osx-arm64 ;;
  *) echo "depz-camera: $(uname -s) on $(uname -m) is not supported" >&2; exit 3 ;;
esac
program="$(cd "$(dirname "$0")" && pwd)/../runtimes/$rid/native/depz-camera"
# a NuGet package keeps no permission to run
[ -x "$program" ] || chmod +x "$program" || exit 1
case "$0" in   # what the program names can be typed: a path with a space in quotes
  *[!A-Za-z0-9/._+,:@%=-]*) DEPZ_CAMERA_COMMAND="sh '$(printf %s "$0" | sed "s/'/'\\\\''/g")'" ;;
  *) DEPZ_CAMERA_COMMAND="sh $0" ;;
esac
export DEPZ_CAMERA_COMMAND
exec "$program" "$@"
