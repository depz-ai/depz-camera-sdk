#!/usr/bin/env bash
# The DEPZ camera plugin as one .deb for a ROS 2 distro, built in that distro's own container.
#
#   packaging/build_deb.sh SDK_DIR [DISTRO=humble] [OUT_DIR=<repo>/build/deb]
#     SDK_DIR  the SDK's release archive, unpacked (depz-sdk-native-<version>-linux-x86_64/ or -linux-aarch64/: lib/, bin/, share/doc/depz/)
#     result   OUT_DIR/ros-<distro>-depz-camera_<version>-1<codename>_<arch>.deb          (humble: jammy, jazzy: noble)
#              OUT_DIR/ros-<distro>-depz-description_<version>-1<codename>_all.deb      (the camera's body for a URDF: xacro files and
#              a launch file, no code: Architecture all, its own package so that a robot's description needs neither driver nor SDK)
#     DOCKER   the container tool (default: docker, else podman)
#     DEPZ_DEB_ARCH  amd64 or arm64: build in that architecture's ROS image (docker.io/<amd64|arm64v8>/ros:..., --platform
#              linux/<arch>; an arm64 build on an x86_64 machine runs under qemu-user binfmt), and the SDK_DIR must be that
#              architecture's archive (-linux-aarch64 for arm64). Unset (the default): the machine's own, docker.io/library/ros:...
#              (the full name and the platform always: podman takes a short ros:... for any registry's image of that tag it already
#              has, docker.io/arm64v8/ros:... too)
#     DEPZ_DEB_PRERELEASE  rcN for a release candidate vX.Y.Z-rcN: the Debian version is X.Y.Z~rcN-1<codename> (older than X.Y.Z)
#
# Inside: the plugin (component, programs, launch files, RViz config), the SDK's libraries, engine plugins and `depz`
# (copied as they are, in their own folder /opt/ros/<distro>/lib/depz_camera_sdk/{lib,bin}: not in /opt/ros/<distro>/lib, which
# every ROS shell has on LD_LIBRARY_PATH, so another copy of the SDK a program of the user's links is never shadowed by this one),
# the udev rule of installer/udev, the licences. Not inside: ROS (Depends), CUDA, TensorRT, the models.
# Only suggested: depth_image_proc, the image compression plugins, RViz. Every file is dpkg's own, no maintainer script:
# `apt remove` takes them all.
# The version is the SDK's. The build refuses (exit 1, no file) when: a test seam's mark is in the SDK's binaries, the SDK's
# version is not package.xml's, a licence file or the udev rule is missing, a name in package.xml is no apt package, a path of
# this machine (a person's home, /home/<name>/; the build's folders) is in a file, a RUNPATH is not relative to the file,
# dpkg-shlibdeps fails or says nothing. A person's home in the SDK's own binaries (an archive built on a laptop without
# make_dist.py's prefix maps) stops the build too, unless DEPZ_DEB_SDK_BUILD_PATHS=allow (a local archive; a release has none).
set -euo pipefail
die() { echo "build_deb: REFUSED: $*" >&2; exit 1; }
HERE=$(cd "$(dirname "$0")/.." && pwd)                  # packages/depz-camera-ros2
PACKAGE_XML=$HERE/depz_camera/package.xml
# A person's home: /home/<name>/ where a path begins (not /runner/home/... of a build container)
PERSONAL='(?<![\w./-])/home/[^/\s"\x27]+/'
DOCKER=${DOCKER:-$(command -v docker || command -v podman || echo docker)}
# the files under the given folders that hold TEXT (a read error stops the build)
holding() { local text=$1 rc=0 files; shift; files=$(grep -rlaF -e "$text" "$@") || rc=$?; ((rc <= 1)) || die "grep failed in $*"; printf '%s' "$files"; }

if [[ -z ${DEPZ_DEB_INSIDE:-} ]]; then                 # ---- on the machine: look at the archive, then build in the container
    REPO=${DEPZ_REPO:-$(git -C "$HERE" rev-parse --show-toplevel)}      # the monorepo: the udev rule of installer/udev is the viewer's, one copy
    SDK=$(realpath "$1"); DISTRO=${2:-humble}; OUT=$(realpath -m "${3:-$REPO/build/deb}")
    case $DISTRO in humble) CODENAME=jammy;; jazzy) CODENAME=noble;; *) die "distro $DISTRO: humble or jazzy";; esac
    UDEV=$REPO/installer/udev/70-depz-camera.rules
    for f in "$SDK"/share/doc/depz/{EULA,LICENSE,NOTICE,THIRD_PARTY_NOTICES-models.txt} "$UDEV"; do [[ -s $f ]] || die "missing file: $f"; done
    [[ -n $(ls -A "$SDK/share/doc/depz/third_party" 2>/dev/null) ]] || die "missing licences of the code linked into the SDK: share/doc/depz/third_party"
    for mark in "recalibration test seam: " "usbfs test seam: "; do   # the SDK's own marks (tools/native/make_dist.py TEST_SEAM_MARKS)
        seams=$(holding "$mark" "$SDK/lib" "$SDK/bin"); [[ -z $seams ]] || die "a test build of the SDK ('$mark'): $seams"
    done
    sdk_libs=("$SDK"/lib/libdepz.so.*.*.*); [[ ${#sdk_libs[@]} == 1 && -f ${sdk_libs[0]} ]] || die "no single lib/libdepz.so.X.Y.Z in $SDK"
    sdk_version=${sdk_libs[0]##*/libdepz.so.}
    version=$(sed -n 's:.*<version>\(.*\)</version>.*:\1:p' "$PACKAGE_XML")
    [[ $version == "$sdk_version" ]] || die "package.xml says $version, the SDK is $sdk_version: the package is the SDK's version"
    desc_version=$(sed -n 's:.*<version>\(.*\)</version>.*:\1:p' "$HERE/depz_description/package.xml")
    [[ $desc_version == "$version" ]] || die "depz_description/package.xml says $desc_version, depz_camera's is $version: one version"
    [[ -z ${DEPZ_DEB_PRERELEASE:-} || $DEPZ_DEB_PRERELEASE =~ ^rc[0-9]+$ ]] || die "DEPZ_DEB_PRERELEASE is rcN, got $DEPZ_DEB_PRERELEASE"
    image=ros:$DISTRO-ros-base-$CODENAME
    case ${DEPZ_DEB_ARCH:-} in
        '') platform=(--platform linux/$([[ $(uname -m) == aarch64 ]] && echo arm64 || echo amd64)); image=docker.io/library/$image ;;
        amd64) platform=(--platform linux/amd64); image=docker.io/amd64/$image; elf=x86-64 ;;
        arm64) platform=(--platform linux/arm64); image=docker.io/arm64v8/$image; elf=aarch64 ;;
        *) die "DEPZ_DEB_ARCH is amd64 or arm64, got $DEPZ_DEB_ARCH" ;;
    esac
    [[ -z ${DEPZ_DEB_ARCH:-} ]] || file -bL "${sdk_libs[0]}" | grep -q "ELF 64-bit.* $elf," ||
        die "the SDK in $SDK is not $DEPZ_DEB_ARCH: $(file -bL "${sdk_libs[0]}")"
    mkdir -p "$OUT"
    exec "$DOCKER" run --rm "${platform[@]}" -v "$SDK":/sdk:ro -v "$HERE":/src:ro -v "$UDEV":/udev.rules:ro -v "$OUT":/out \
        -e DEPZ_DEB_INSIDE=1 -e DEPZ_DEB_DISTRO="$DISTRO" -e DEPZ_DEB_VERSION="$version" -e DEPZ_DEB_OWNER="$(id -u):$(id -g)" \
        -e DEPZ_DEB_JOBS="${DEPZ_DEB_JOBS:-}" -e DEPZ_DEB_SDK_BUILD_PATHS="${DEPZ_DEB_SDK_BUILD_PATHS:-}" -e DEPZ_DEB_PRERELEASE="${DEPZ_DEB_PRERELEASE:-}" -e DEPZ_DEB_ARCH="${DEPZ_DEB_ARCH:-}" -e SHLIBDEPS="${SHLIBDEPS:-dpkg-shlibdeps}" \
        "$image" bash /src/packaging/build_deb.sh
fi

# ---- in the container
DISTRO=$DEPZ_DEB_DISTRO; VERSION=$DEPZ_DEB_VERSION; PREFIX=/opt/ros/$DISTRO; SDK=/sdk; OUT=/out
CODENAME=$(. /etc/os-release; echo "$VERSION_CODENAME")
ARCH=$(dpkg --print-architecture)
[[ -z ${DEPZ_DEB_ARCH:-} || $ARCH == "$DEPZ_DEB_ARCH" ]] || die "the container is $ARCH, DEPZ_DEB_ARCH is $DEPZ_DEB_ARCH"
NAME=ros-$DISTRO-depz-camera; FULL=$VERSION${DEPZ_DEB_PRERELEASE:+~$DEPZ_DEB_PRERELEASE}-1$CODENAME
WORK=/tmp/deb; STAGE=$WORK/stage; DOC=$STAGE/usr/share/doc/$NAME
PACKAGE_XML=/src/depz_camera/package.xml
export DEBIAN_FRONTEND=noninteractive
# package.xml's names under the given tags as apt packages: rclcpp_components -> ros-humble-rclcpp-components
ros_apt() { python3 -c 'import sys, xml.etree.ElementTree as ET
root = ET.parse(sys.argv[1]).getroot()
print(*(f"ros-{sys.argv[2]}-" + e.text.replace("_", "-") for tag in sys.argv[3:] for e in root.findall(tag)))' "$PACKAGE_XML" "$DISTRO" "$@"; }
# Suggested, not depended on: depz_cloud.launch.py runs on another computer (depth_image_proc brings 320 packages, OpenCV and GTK
# among them), the compression plugins serve a Wi-Fi link, RViz a screen
SUGGESTS="ros-$DISTRO-depth-image-proc ros-$DISTRO-image-transport-plugins ros-$DISTRO-rviz2"
[[ -s /usr/share/common-licenses/Apache-2.0 ]] || die "no /usr/share/common-licenses/Apache-2.0 (the plugin's licence is a reference to it)"

# 1. the plugin, built here against the SDK; the package.xml's names must all be apt packages. The image's ROS is brought up to
# date first: a newer rclcpp from apt next to the image's older rcl does not link
apt-get update -qq
apt-get dist-upgrade -y -qq > /dev/null
build_deps=$(ros_apt buildtool_depend depend); run_deps=
for p in $(ros_apt depend exec_depend); do [[ " $SUGGESTS " == *" $p "* ]] || run_deps+=" $p"; done
[[ $run_deps == *ros-$DISTRO-launch-ros* ]] || die "package.xml gave no dependencies: $run_deps"
apt-get install -y -qq --no-install-recommends $build_deps
for p in $run_deps $SUGGESTS; do apt-cache show "$p" > /dev/null 2>&1 || die "$p is no apt package (package.xml or Suggests)"; done   # one by one: a list passes when any name is known
set +u; . "$PREFIX/setup.bash"; set -u
cmake -S /src/depz_camera -B $WORK/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" -DBUILD_TESTING=OFF \
      -DDEPZ_PACKAGE=ON -Ddepz_DIR=$SDK/lib/cmake/depz
cmake --build $WORK/build -j "${DEPZ_DEB_JOBS:-$(nproc)}"
DESTDIR=$STAGE cmake --install $WORK/build --strip

# 2. the SDK as it is, in the archive's own layout (bin/depz finds lib/ by its RUNPATH $ORIGIN/../lib, the engine plugins are
# beside libdepz_inference, where it looks for them), libraries not executable; the licences, the rule
SDKDIR=$PREFIX/lib/depz_camera_sdk
install -d "$STAGE$SDKDIR/lib" "$STAGE/usr/bin" "$DOC"
cp -a "$SDK"/lib/libdepz*.so.[0-9]* "$SDK/lib/depz-engines" "$STAGE$SDKDIR/lib/"     # no libX.so: nothing here links
find "$STAGE$SDKDIR/lib" -type f -exec chmod 644 {} +
install -Dm755 "$SDK/bin/depz" "$STAGE$SDKDIR/bin/depz"
ln -s "$SDKDIR/bin/depz" "$STAGE/usr/bin/depz"          # RUNPATH $ORIGIN/../lib is the real file's: a symlink is resolved
cp -a "$SDK"/share/doc/depz/{EULA,LICENSE,NOTICE,THIRD_PARTY_NOTICES-models.txt,third_party} "$DOC/"
install -Dm644 /udev.rules "$STAGE/usr/lib/udev/rules.d/70-depz-camera.rules"
MAINTAINER=$(python3 -c 'import sys, xml.etree.ElementTree as ET
m = ET.parse(sys.argv[1]).getroot().find("maintainer"); print("%s <%s>" % (m.text, m.get("email")))' "$PACKAGE_XML")
{   # DEP-5. Paths are the installed ones (the last matching paragraph wins)
    cat <<TXT
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: depz_camera
Upstream-Contact: $MAINTAINER
Source: https://github.com/depz-ai/depz-camera-sdk
Comment: Two licences meet in this package. The ROS 2 plugin is open source, Apache-2.0. The SDK's libraries, its engine
 plugins and its depz command are closed software under the DEPZ Camera Software License Agreement (below, and in
 /usr/share/doc/$NAME/EULA). The SDK's libraries carry open code linked in statically: OpenCV (Apache-2.0),
 nlohmann/json (MIT), Eigen (MPL-2.0); their licence texts and sources are named in NOTICE and third_party/ beside this file.
 NVIDIA's CUDA, cuDNN and TensorRT are not in the package: they come with an engine pack, under NVIDIA's licences.

Files: *
Copyright: 2026 DEPZ
License: Apache-2.0

Files: opt/ros/$DISTRO/lib/depz_camera_sdk/* usr/bin/depz usr/share/doc/$NAME/EULA
Copyright: 2026 Uhplast Sp. z o.o. (DEPZ)
License: DEPZ-EULA

License: Apache-2.0
 On Debian systems, the complete text of the Apache License 2.0 can be found in /usr/share/common-licenses/Apache-2.0.

License: DEPZ-EULA
TXT
    sed 's/^$/./; s/^/ /' "$SDK/share/doc/depz/EULA"
} > "$DOC/copyright"
printf '%s (%s) %s; urgency=medium\n\n  * The SDK %s, with the ROS 2 plugin.\n\n -- %s  %s\n' "$NAME" "$FULL" "$CODENAME" "$VERSION" \
    "$MAINTAINER" "$(date -R)" | gzip -9n > "$DOC/changelog.Debian.gz"
# lintian: ROS lives in /opt/ros by design (every ROS package says so); the SDK carries OpenCV's libjpeg and zlib linked in (NOTICE);
# the launch files' bytecode is made here, for the distro's own Python, so that a root's `ros2 launch` writes nothing into the package
# (a folder with a file dpkg does not own is not removed) and no maintainer script is needed: `apt remove` takes everything.
# A pattern starts with * because lintian 2.114 (Ubuntu 22.04) prints the path as it is and 2.117 (24.04) in brackets: [opt/ros/].
install -Dm644 /dev/stdin "$STAGE/usr/share/lintian/overrides/$NAME" <<TXT
$NAME: dir-or-file-in-opt *opt/ros/*
$NAME: embedded-library *opt/ros/$DISTRO/lib/depz_camera_sdk/lib/libdepz.so.*
$NAME: package-installs-python-pycache-dir *opt/ros/$DISTRO/share/depz_camera/launch/__pycache__/*
TXT
python3 -m compileall -q --invalidation-mode unchecked-hash -d "$PREFIX/share/depz_camera/launch" "$STAGE$PREFIX/share/depz_camera/launch"
chmod -R go-w,a+r "$STAGE"

# 3. refuse a package that carries this machine, or a path it does not own
elves=$(find "$STAGE" -type f -exec sh -c 'head -c4 "$1" | tail -c3 | grep -q ELF' _ {} \; -print)
for f in $elves; do
    readelf -d "$f" | grep -E '\((RPATH|RUNPATH)\)' | grep -qv '\[\$ORIGIN' && die "an absolute RUNPATH in ${f#$STAGE}"
done
leaks=$(holding /sdk/ "$STAGE"; holding $WORK/ "$STAGE"; holding /src/depz_camera "$STAGE"); [[ -z $leaks ]] || die "a build folder of this container is in: $leaks"
own=$(grep -rlaP "$PERSONAL" "$STAGE" --exclude-dir=depz_camera_sdk || true)
[[ -z $own ]] || die "a path of the build machine (a person's home, /home/<name>/) is in our own files: $own"
sdk_home=$({ grep -raoP "$PERSONAL" "$STAGE$SDKDIR" || true; } | wc -l)
if ((sdk_home)); then
    [[ ${DEPZ_DEB_SDK_BUILD_PATHS:-} == allow ]] || die "the SDK's binaries hold $sdk_home paths of the machine that built them (a person's home, /home/<name>/): rebuild the archive with make_dist.py (its prefix maps), or DEPZ_DEB_SDK_BUILD_PATHS=allow for a local archive"
    echo "build_deb: note: the SDK's binaries hold $sdk_home /home/<name>/ strings (allowed): this .deb is not for a release" >&2
fi

# 4. Depends: what dpkg-shlibdeps finds in the ELF files, then package.xml's ROS packages (ROS's own libraries have no shlibs info)
mkdir -p "$STAGE/DEBIAN" $WORK/shlibs/debian; touch $WORK/shlibs/debian/control      # DEBIAN: dpkg-shlibdeps reads $ORIGIN against the package's tree
shlibs=$(cd $WORK/shlibs && LD_LIBRARY_PATH=$STAGE$PREFIX/lib:$STAGE$SDKDIR/lib:$LD_LIBRARY_PATH $SHLIBDEPS -O --ignore-missing-info \
         -l"$STAGE$PREFIX/lib" -l"$STAGE$SDKDIR/lib" $elves \
         2> >(grep -v "can't extract name and version" >&2)) || die "$SHLIBDEPS failed"      # ROS's libraries have no version in the name
shlibs=${shlibs#shlibs:Depends=}
[[ $shlibs == *libc6* && $shlibs == *libstdc++6* ]] || die "$SHLIBDEPS found no libc6 and libstdc++6 in the binaries: '$shlibs'"
cat > "$STAGE/DEBIAN/control" <<TXT
Package: $NAME
Version: $FULL
Architecture: $ARCH
Maintainer: $MAINTAINER
Installed-Size: $(du -sk "$STAGE" | cut -f1)
Depends: $shlibs, $(echo $run_deps | sed 's/ /, /g')
Suggests: ${SUGGESTS// /, }
Section: misc
Priority: optional
Homepage: https://depz.ai
Description: DEPZ stereo camera driver for ROS 2 ${DISTRO^}
 One node for each DEPZ camera: the rectified stereo pair, camera_info, metric
 depth, an organized point cloud, TF and diagnostics. With the SDK's libraries
 (closed, DEPZ Camera Software License Agreement), the depz command and the
 udev rule. CUDA and TensorRT are not included: depz engines install adds them.
 Start: ros2 launch depz_camera depz_cameras.launch.py
TXT
dpkg-deb --root-owner-group -Zxz --build "$STAGE" "$OUT/${NAME}_${FULL}_$ARCH.deb"
chown "$DEPZ_DEB_OWNER" "$OUT/${NAME}_${FULL}_$ARCH.deb"
echo "build_deb: ${NAME}_${FULL}_$ARCH.deb $(du -h "$OUT/${NAME}_${FULL}_$ARCH.deb" | cut -f1), $(dpkg-deb -c "$OUT/${NAME}_${FULL}_$ARCH.deb" | wc -l) entries"

# 5. depz_description: the xacro files and the launch file, Architecture all, Depends = its package.xml's exec_depends
DNAME=ros-$DISTRO-depz-description; DSTAGE=$WORK/dstage; DDOC=$DSTAGE/usr/share/doc/$DNAME
PACKAGE_XML=/src/depz_description/package.xml
cmake -S /src/depz_description -B $WORK/dbuild -DCMAKE_INSTALL_PREFIX="$PREFIX" -DBUILD_TESTING=OFF
DESTDIR=$DSTAGE cmake --install $WORK/dbuild
d_deps=$(ros_apt exec_depend); [[ $d_deps == *ros-$DISTRO-xacro* ]] || die "depz_description's package.xml gave no dependencies: $d_deps"
for p in $d_deps; do apt-cache show "$p" > /dev/null 2>&1 || die "$p is no apt package (depz_description's package.xml)"; done
[[ -z $(find "$DSTAGE" -type f -exec sh -c 'head -c4 "$1" | tail -c3 | grep -q ELF' _ {} \; -print) ]] || die "a binary in depz_description"
install -d "$DDOC"
cat > "$DDOC/copyright" <<TXT
Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: depz_description
Upstream-Contact: $MAINTAINER
Source: https://github.com/depz-ai/depz-camera-sdk

Files: *
Copyright: 2026 DEPZ
License: Apache-2.0
 On Debian systems, the complete text of the Apache License 2.0 can be found in /usr/share/common-licenses/Apache-2.0.
TXT
printf '%s (%s) %s; urgency=medium\n\n  * The DEPZ cameras for a robot description, with the SDK %s.\n\n -- %s  %s\n' "$DNAME" "$FULL" "$CODENAME" \
    "$VERSION" "$MAINTAINER" "$(date -R)" | gzip -9n > "$DDOC/changelog.Debian.gz"
install -Dm644 /dev/stdin "$DSTAGE/usr/share/lintian/overrides/$DNAME" <<TXT
$DNAME: dir-or-file-in-opt *opt/ros/*
$DNAME: package-installs-python-pycache-dir *opt/ros/$DISTRO/share/depz_description/launch/__pycache__/*
TXT
python3 -m compileall -q --invalidation-mode unchecked-hash -d "$PREFIX/share/depz_description/launch" "$DSTAGE$PREFIX/share/depz_description/launch"
chmod -R go-w,a+r "$DSTAGE"
leaks=$(holding /src/depz_description "$DSTAGE"; holding $WORK/ "$DSTAGE"); [[ -z $leaks ]] || die "a build folder of this container is in: $leaks"
own=$(grep -rlaP "$PERSONAL" "$DSTAGE" || true); [[ -z $own ]] || die "a path of the build machine is in: $own"
mkdir -p "$DSTAGE/DEBIAN"
cat > "$DSTAGE/DEBIAN/control" <<TXT
Package: $DNAME
Version: $FULL
Architecture: all
Maintainer: $MAINTAINER
Installed-Size: $(du -sk "$DSTAGE" | cut -f1)
Depends: $(echo $d_deps | sed 's/ /, /g')
Section: misc
Priority: optional
Homepage: https://depz.ai
Description: DEPZ stereo cameras for a ROS 2 ${DISTRO^} robot description
 The DEPZ cameras' bodies for a robot's URDF: a xacro macro for each model
 (the box of the housing with the left eye at the link's origin), an example
 robot and a launch file for robot_state_publisher. No code; the camera driver
 is ros-$DISTRO-depz-camera.
TXT
dpkg-deb --root-owner-group -Zxz --build "$DSTAGE" "$OUT/${DNAME}_${FULL}_all.deb"
chown "$DEPZ_DEB_OWNER" "$OUT/${DNAME}_${FULL}_all.deb"
echo "build_deb: ${DNAME}_${FULL}_all.deb $(du -h "$OUT/${DNAME}_${FULL}_all.deb" | cut -f1), $(dpkg-deb -c "$OUT/${DNAME}_${FULL}_all.deb" | wc -l) entries"
