#!/usr/bin/env bash
# Each refusal of build_deb.sh, proven by a build that has to fail: exit != 0, the reason in the message, no .deb written.
#
#   packaging/test_refusals.sh SDK_DIR      (the first eight stop before the container starts; the rest build ~1 min each in one;
#                                            DOCKER: the container tool, default docker, else podman)
set -uo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd); REPO=${DEPZ_REPO:-$(git -C "$HERE" rev-parse --show-toplevel)}
SDK=$(realpath "$1"); W=
mkdir -p /var/tmp/depz-ros2-refusals                      # one run at a time; deleted in this folder only, its path literal
empty_work() { find /var/tmp/depz-ros2-refusals -mindepth 1 -delete; }
trap empty_work EXIT
V=$(cd "$SDK/lib" && ls libdepz.so.*.*.* | sed 's/^libdepz\.so\.//')   # the SDK's version
bad=0
fresh() {                                                # a copy of the SDK archive and of the plugin (with the udev rule it takes from the repo)
    empty_work; W=$(mktemp -d /var/tmp/depz-ros2-refusals/XXXXXX); cp -a "$SDK" "$W/sdk"
    mkdir -p "$W/tree/packages" "$W/tree/installer"; cp -a "$HERE" "$W/tree/packages/depz-camera-ros2"; cp -a "$REPO/installer/udev" "$W/tree/installer/"
    TREE=$W/tree/packages/depz-camera-ros2
}
refused() {                                              # refused NAME REASON [ENV=...]: the build of the copies must stop with REASON
    local name=$1 reason=$2 out rc=0; shift 2
    out=$(env DEPZ_REPO="$W/tree" "$@" bash "$TREE/packaging/build_deb.sh" "$W/sdk" humble "$W/out" 2>&1) || rc=$?
    if ((rc != 0)) && [[ $out == *"REFUSED: "*"$reason"* ]] && ! compgen -G "$W/out/*.deb" > /dev/null; then echo "ok    $name"
    else echo "FAIL  $name (exit $rc, wanted '$reason'): $(tail -2 <<< "$out")"; bad=$((bad + 1)); fi
}
ALLOW=DEPZ_DEB_SDK_BUILD_PATHS=allow

fresh; printf 'recalibration test seam: ' >> "$W/sdk/lib/libdepz_depth.so.$V";   refused "a recalibration test seam in a library" "a test build of the SDK"
fresh; printf 'usbfs test seam: ' >> "$W/sdk/lib/libdepz_inference.so.$V";       refused "a usbfs test seam in a library" "a test build of the SDK"
fresh; mv "$W/sdk/lib/libdepz.so.$V" "$W/sdk/lib/libdepz.so.9.9.9";             refused "the SDK's version is not package.xml's" "the package is the SDK's version"
fresh; mv "$W/sdk/share/doc/depz/EULA" "$W/";                                              refused "no EULA" "missing file"
fresh; mv "$W/sdk/share/doc/depz/third_party" "$W/";                                    refused "no third_party licences" "third_party"
fresh; mv "$W/tree/installer/udev" "$W/";                                               refused "no udev rule" "missing file"
other=$(file -bL "$SDK/lib/libdepz.so.$V" | grep -q aarch64 && echo amd64 || echo arm64)   # the architecture the SDK is not
fresh;                                                                               refused "an SDK of another architecture" "is not $other" DEPZ_DEB_ARCH=$other
fresh;                                                                               refused "an unknown DEPZ_DEB_ARCH" "amd64 or arm64" DEPZ_DEB_ARCH=riscv64
fresh; echo '# /home/someone/depz' >> "$TREE/depz_camera/launch/depz_cameras.launch.py"; refused "/home/ in a file of ours" "our own files"
# a person's home planted in a copy of the archive's library (a release archive has none: make_dist.py's prefix maps); a build
# container's /runner/home/... is no person's and passes
fresh; printf '\0/home/someone/depz/src/x.cpp\0' >> "$W/sdk/lib/libdepz.so.$V";      refused "a person's home in the SDK's binaries" "paths of the machine that built them"
fresh;                                                                               refused "dpkg-shlibdeps fails" "failed" $ALLOW SHLIBDEPS=false
fresh;                                                                               refused "dpkg-shlibdeps says nothing" "found no libc6" $ALLOW SHLIBDEPS=true
fresh; sed -i 's/ -DDEPZ_PACKAGE=ON//' "$TREE/packaging/build_deb.sh"; refused "an absolute RUNPATH" "an absolute RUNPATH" $ALLOW
fresh; sed -i 's|<exec_depend>ros2launch</exec_depend>|<exec_depend>no_such_package</exec_depend>|' "$TREE/depz_camera/package.xml"; refused "a name that is no apt package" "no apt package" $ALLOW
built() {                                                # built NAME [ENV=...]: the build of the copies must pass
    local name=$1 out rc=0; shift
    out=$(env DEPZ_REPO="$W/tree" "$@" bash "$TREE/packaging/build_deb.sh" "$W/sdk" humble "$W/out" 2>&1) || rc=$?
    if ((rc == 0)) && compgen -G "$W/out/*.deb" > /dev/null; then echo "ok    $name"
    else echo "FAIL  $name (exit $rc): $(tail -2 <<< "$out")"; bad=$((bad + 1)); fi
}
fresh; printf '\0/runner/home/manylinux/home-x86_64/.cache/x.cpp\0' >> "$W/sdk/lib/libdepz.so.$V"; built "a build container's /runner/home/ is no person's home"
echo "refusals: $bad failed"; ((bad == 0))
