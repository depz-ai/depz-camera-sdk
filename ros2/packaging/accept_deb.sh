#!/usr/bin/env bash
# The README's path on a clean Ubuntu, checked: what a user does with the .deb, and that it leaves nothing behind.
#
#   packaging/accept_deb.sh DEB SDK_DIR [REPORT_DIR]      (humble: ubuntu:22.04, jazzy: ubuntu:24.04; DOCKER: the container tool,
#                                                          default docker, else podman)
#     DEPZ_ACCEPT_IMAGE=<image> names the base. Default: depz-accept:<distro>-<codename> when it exists (that Ubuntu with ros-base and
#     lintian already in: ~1 min), else the bare Ubuntu. The release run is from the bare one: DEPZ_ACCEPT_IMAGE=docker.io/library/ubuntu:22.04 (~5 min).
#     DEPZ_DEB_ARCH=amd64|arm64: run in that architecture's images (--platform linux/<arch>, docker.io/<amd64|arm64v8>/ubuntu and
#     .../ros; an arm64 run on an x86_64 machine is under qemu-user binfmt, slow: the waits of the launch's check are then
#     DEPZ_ACCEPT_SCALE=8 times longer, the default of an emulated run; and its ROS runs on Cyclone DDS, rmw_cyclonedds_cpp from the
#     same apt source installed with ros-base: Fast DDS, the default, finds no other node under qemu-user, measured 2026-12-23);
#     the DEB must be of that architecture.
#     The description's .deb, ros-<distro>-depz-description_<the same version>_all.deb, is taken from beside DEB.
#     In a fresh container: ROS ros-base from the ROS apt source (the source file is the official ROS image's), `apt install ./DEB`,
#     the SDK's files equal the archive's (sha256), RUNPATH and ldd, `depz --version`, a launch on the SDK's tiny stereo recording
#     (rate of left/image_rect and depth/image_rect: ros2 topic hz), `ros2 run depz_camera doctor` (no camera: one FAIL), the node stops on SIGINT, `apt remove` and
#     `autoremove --purge`: the files under /opt /usr /etc /var/lib are those of before the .deb, then lintian.
#   Prints one JSON line {pass, fails, ...} (and writes REPORT_DIR/accept.json, the logs beside it); exit 1 on a failure.
set -uo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)                  # packages/depz-camera-ros2

if [[ -z ${DEPZ_ACCEPT_INSIDE:-} ]]; then               # ---- on the machine
    REPO=${DEPZ_REPO:-$(git -C "$HERE" rev-parse --show-toplevel)}
    DEB=$(realpath "$1"); SDK=$(realpath "$2"); REPORT=$(realpath -m "${3:-$REPO/build/accept}")
    DISTRO=$(dpkg-deb -f "$DEB" Package | sed 's/^ros-\(.*\)-depz-camera$/\1/')
    case $DISTRO in humble) CODENAME=jammy; UBUNTU=22.04;; jazzy) CODENAME=noble; UBUNTU=24.04;; *) echo "accept: not a depz-camera .deb: $DEB" >&2; exit 1;; esac
    DESC=$(dirname "$DEB")/ros-$DISTRO-depz-description_$(dpkg-deb -f "$DEB" Version)_all.deb
    [[ -s $DESC ]] || { echo "accept: no $DESC beside the driver's .deb (build_deb.sh makes both)" >&2; exit 1; }
    DOCKER=${DOCKER:-$(command -v docker || command -v podman || echo docker)}
    platform=(); hub=docker.io/library/                 # (never a short name: podman takes ros:... for docker.io/arm64v8/ros:... when it has that)
    case ${DEPZ_DEB_ARCH:-} in
        '') ;;
        amd64|arm64) platform=(--platform linux/$DEPZ_DEB_ARCH); hub=docker.io/$([[ $DEPZ_DEB_ARCH == arm64 ]] && echo arm64v8 || echo amd64)/ ;;
        *) echo "accept: DEPZ_DEB_ARCH is amd64 or arm64, got $DEPZ_DEB_ARCH" >&2; exit 1 ;;
    esac
    deb_arch=$(dpkg-deb -f "$DEB" Architecture)
    [[ -z ${DEPZ_DEB_ARCH:-} || $deb_arch == "$DEPZ_DEB_ARCH" ]] || { echo "accept: $DEB is $deb_arch, DEPZ_DEB_ARCH is $DEPZ_DEB_ARCH" >&2; exit 1; }
    ((${#platform[@]})) || platform=(--platform linux/$deb_arch)
    EMULATED=0; [[ -z ${DEPZ_DEB_ARCH:-} || $DEPZ_DEB_ARCH == "$(dpkg --print-architecture)" ]] || EMULATED=1
    SCALE=${DEPZ_ACCEPT_SCALE:-$( ((EMULATED)) && echo 8 || echo 1)}
    RMW=$( ((EMULATED)) && echo rmw_cyclonedds_cpp)
    [[ $SCALE =~ ^[1-9][0-9]?$ ]] || { echo "accept: DEPZ_ACCEPT_SCALE is 1..99, got $SCALE" >&2; exit 1; }
    BASE=${DEPZ_ACCEPT_IMAGE:-${hub}ubuntu:$UBUNTU}
    [[ -n ${DEPZ_ACCEPT_IMAGE:-}${DEPZ_DEB_ARCH:-} ]] || ! "$DOCKER" image inspect "depz-accept:$DISTRO-$CODENAME" > /dev/null 2>&1 || BASE=depz-accept:$DISTRO-$CODENAME
    mkdir -p "$REPORT"
    "$DOCKER" run --rm "${platform[@]}" "${hub}ros:$DISTRO-ros-base-$CODENAME" cat /etc/apt/sources.list.d/ros2.sources | sed 's/^Types:.*/Types: deb/' > "$REPORT/ros2.sources"
    exec "$DOCKER" run --rm "${platform[@]}" -v "$DEB":/deb/"$(basename "$DEB")":ro -v "$DESC":/desc/"$(basename "$DESC")":ro -v "$SDK":/sdk:ro -v "$HERE":/src:ro \
        -v "$REPO/contracts/recording/tiny_stereo.mkv":/rec/tiny_stereo.mkv:ro -v "$REPORT":/report \
        -e DEPZ_ACCEPT_INSIDE=1 -e DEPZ_ACCEPT_DISTRO="$DISTRO" -e DEPZ_ACCEPT_SCALE="$SCALE" -e DEPZ_ACCEPT_RMW="$RMW" "$BASE" bash /src/packaging/accept_deb.sh
fi

# ---- in the container, as root (a user with sudo types the same)
DISTRO=$DEPZ_ACCEPT_DISTRO; S=${DEPZ_ACCEPT_SCALE:-1}; PREFIX=/opt/ros/$DISTRO; R=/report; NS=test
export DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8
DEB=$(ls /deb/*.deb); NAME=ros-$DISTRO-depz-camera
DESC=$(ls /desc/*.deb); DNAME=ros-$DISTRO-depz-description
fails=(); declare -A m                                   # m: what was measured
fail() { fails+=("$1"); echo "accept: FAIL: $1" >&2; }
snapshot() { find /opt /usr /etc /var/lib -xdev -not -path '*/__pycache__*' -not -path '/var/lib/apt/lists*' | sort; }
now() { date +%s.%N; }

# 1. ROS as its page says: the apt source (the official ROS image's file), then the package
t0=$(now)
cp /report/ros2.sources /etc/apt/sources.list.d/ros2.sources
apt-get update -q > $R/apt-update.log 2>&1 || fail "apt update"
dpkg -s ros-$DISTRO-ros-base > /dev/null 2>&1 || apt-get install -y -q ros-$DISTRO-ros-base > $R/ros-install.log 2>&1 || fail "install ros-base"
if [[ -n ${DEPZ_ACCEPT_RMW:-} ]]; then                   # an emulated run: Cyclone DDS (see the top), before the snapshot
    apt-get install -y -q ros-$DISTRO-${DEPZ_ACCEPT_RMW//_/-} >> $R/ros-install.log 2>&1 || fail "install $DEPZ_ACCEPT_RMW"
    export RMW_IMPLEMENTATION=$DEPZ_ACCEPT_RMW; m[rmw]=$DEPZ_ACCEPT_RMW
fi
m[ros_install_s]=$(awk -v a="$t0" -v b="$(now)" 'BEGIN { printf "%.0f", b - a }')
snapshot > $R/files-before.txt; dpkg-query -W -f='${Package}\n' | sort > $R/packages-before.txt
home_before=$(find /root -xdev -type f 2>/dev/null | sort)

# 2. the .deb by apt, as the README says
t0=$(now)
apt-get install -y -q "$DEB" > $R/deb-install.log 2>&1 || { tail -20 $R/deb-install.log; fail "apt install ./the .deb"; }
m[deb_install_s]=$(awk -v a="$t0" -v b="$(now)" 'BEGIN { printf "%.1f", b - a }')
m[files]=$(dpkg -L $NAME | wc -l); m[depends]=$(dpkg -s $NAME | sed -n 's/^Depends: //p')
m[ros_packages_pulled_by_deb]=$(grep -c '^Setting up' $R/deb-install.log)

# 3. what is installed: the SDK's files are the archive's (in their own folder, off LD_LIBRARY_PATH), every RUNPATH is relative,
# nothing is "not found"
SDKDIR=$PREFIX/lib/depz_camera_sdk
sdk_files=$(cd /sdk && echo lib/libdepz*.so.[0-9]*.[0-9]*.[0-9]* bin/depz $(find lib/depz-engines -type f | sort))   # (arm64: mnn-3.6.2/)
diff <(cd /sdk && sha256sum $sdk_files) <(cd $SDKDIR && sha256sum $sdk_files) > $R/sha256.diff || fail "an SDK file differs from the archive's"
[[ -z $(ls $PREFIX/lib/libdepz.so* $PREFIX/lib/libdepz_inference.so* $PREFIX/lib/libdepz_depth.so* 2> /dev/null) ]] ||
    fail "an SDK library in $PREFIX/lib (every ROS shell's LD_LIBRARY_PATH)"
m[sdk_files_equal]=$(echo $sdk_files | wc -w)
: > $R/runpath.txt; not_found=0
set +u; . $PREFIX/setup.bash; set -u
for f in $PREFIX/lib/depz_camera/{camera_node,list_cameras,doctor,fetch_model,save_calibration} $PREFIX/lib/libdepz_camera_component.so $SDKDIR/lib/libdepz{,_inference,_depth}.so.1 $SDKDIR/bin/depz; do
    echo "$f: $(readelf -d "$f" | sed -n 's/.*(RUNPATH).*\[\(.*\)\]/\1/p')" >> $R/runpath.txt
    n=$(ldd "$f" | grep -c 'not found'); not_found=$((not_found + n)); ((n == 0)) || { ldd "$f" | grep 'not found' >&2; fail "ldd: not found in $f"; }
done
grep -q '/home\|/sdk\|/tmp' $R/runpath.txt && fail "a build path in a RUNPATH"
m[ldd_not_found]=$not_found
m[depz_version]=$(env -i /usr/bin/depz --version)                     # no ROS in its environment
[[ ${m[depz_version]} == "depz $(sed -n 's:.*<version>\(.*\)</version>.*:\1:p' $PREFIX/share/depz_camera/package.xml)" ]] || fail "depz --version is ${m[depz_version]}"
[[ -s /usr/lib/udev/rules.d/70-depz-camera.rules ]] || fail "no udev rule"
ros2 pkg prefix depz_camera > /dev/null || fail "ros2 does not find depz_camera"
ros2 launch depz_camera depz_cameras.launch.py --show-args > $R/show-args.txt 2>&1 || fail "ros2 launch --show-args"
# the robot description, the second .deb: its files are in it, xacro makes the example's URDF for each model and urdfdom reads it, the
# node's frames are not in it (only with optical_frames:=true)
apt-get install -y -q "$DESC" > $R/desc-install.log 2>&1 || { tail -20 $R/desc-install.log; fail "apt install ./the description's .deb"; }
m[desc_depends]=$(dpkg -s $DNAME | sed -n 's/^Depends: //p'); m[desc_architecture]=$(dpkg -s $DNAME | sed -n 's/^Architecture: //p')
[[ ${m[desc_architecture]} == all ]] || fail "the description's .deb is ${m[desc_architecture]}, not all"
[[ -z $(find $PREFIX/share/depz_camera -name '*.xacro' -o -name 'depz_description.launch.py') ]] || fail "a description file in the driver's package"
export PYTHONDONTWRITEBYTECODE=1                        # xacro as root would leave a __pycache__ in a folder the .deb's package does not own
urdf=$PREFIX/share/depz_description/urdf; launch=$PREFIX/share/depz_description/launch/depz_description.launch.py
[[ -s $urdf/depz_camera.urdf.xacro && -s $urdf/example_robot.urdf.xacro && -s $launch ]] || fail "the robot description is not in its package"
ros2 launch depz_description depz_description.launch.py --show-args > $R/desc-show-args.txt 2>&1 || fail "ros2 launch depz_description --show-args"
xacro $urdf/example_robot.urdf.xacro optical_frames:=true > $R/example-optical.urdf 2> $R/example-optical.err && check_urdf $R/example-optical.urdf > /dev/null 2>&1 &&
    grep -q 'depz_right_optical_frame' $R/example-optical.urdf || fail "the description with optical_frames:=true"
m[urdf_models]=0
for model in minima clarity varius_ultra_short varius_v_ultra_short varius_short varius_regular varius_long; do
    xacro $urdf/example_robot.urdf.xacro model:=$model > $R/example-$model.urdf 2> $R/example-$model.err && check_urdf $R/example-$model.urdf > $R/example-$model.txt 2>&1 &&
        ! grep -q '_optical_frame"' $R/example-$model.urdf && m[urdf_models]=$((m[urdf_models] + 1)) || fail "the robot description of model $model"
done
xacro $urdf/example_robot.urdf.xacro model:=bogus > /dev/null 2> $R/example-bogus.err && fail "xacro took an unknown model"
grep -q "unknown model bogus" $R/example-bogus.err || fail "xacro: no message for an unknown model"
ros2 run depz_camera fetch_model sgbm 360x640 > $R/fetch-model.txt 2>&1 && grep -q '^sgbm 360x640: 0 file' $R/fetch-model.txt || fail "fetch_model sgbm"
env -i HOME=/root /usr/bin/depz engines list --json > $R/engines.json 2>&1; m[engines_list_exit]=$?
# doctor, with the SDK's test switch that lists no real camera: a container shows its host's /sys, so without it a laptop with a camera
# plugged in would be a different run from a build server. Then the one FAIL is the camera, four WARNs are the compression plugins,
# depth_image_proc and RViz (the .deb only suggests them), a fifth may be the host's NVIDIA GPU (/proc is the host's too); the udev rule is the .deb's
DEPZ_TEST_NO_DEVICES=1 ros2 run depz_camera doctor > $R/doctor.txt 2>&1; m[doctor_exit]=$?
m[doctor_fail]=$(grep -c '^FAIL' $R/doctor.txt); m[doctor_warn]=$(grep -c '^WARN' $R/doctor.txt)
m[doctor_warn_apt]=$(grep -c "^WARN.*sudo apt install ros-$DISTRO-" $R/doctor.txt)
[[ ${m[doctor_exit]} == 1 && ${m[doctor_fail]} == 1 && $(grep '^FAIL' $R/doctor.txt) == "FAIL  no camera: "* && ${m[doctor_warn_apt]} == 4 &&
   $(grep '^WARN' $R/doctor.txt | grep -vc 'NVIDIA GPU') == 4 ]] ||
    fail "doctor: exit ${m[doctor_exit]}, ${m[doctor_fail]} FAIL, ${m[doctor_warn]} WARN (wanted 1, the camera, and 4 with an apt line: the ROS packages)"
grep -q "^OK    versions: package $(sed -n 's:.*<version>\(.*\)</version>.*:\1:p' $PREFIX/share/depz_camera/package.xml), SDK library .*, ROS $DISTRO\$" $R/doctor.txt || fail "doctor: no versions line"
grep -q '^OK    udev rule' $R/doctor.txt || fail "doctor: does not find the udev rule"

# 4. the node on a recording: topics, rates, a clean stop
set -m                                                   # job control: a background job keeps SIGINT (a script's would ignore it)
ros2 launch depz_camera depz_cameras.launch.py cameras:=$NS=/rec/tiny_stereo.mkv > $R/launch.log 2>&1 &
launch=$!
sleep $((8 * S))
# a topic is echoed once it is published: ros2 topic echo asked too early says "does not appear to be published yet" and
# prints nothing
# (the output whole, not into grep -q: grep would stop reading at its line, ros2 then dies of EPIPE and pipefail fails the test)
published() { local i; for i in $(seq 60); do [[ $(ros2 topic info "/$NS/$1" 2> /dev/null) =~ (^|$'\n')'Publisher count: '[1-9] ]] && return 0; sleep 0.5; done; return 1; }
((S == 1)) || { published left/image_rect; published depth/image_rect; }   # emulated: the node may come up slowly on a busy machine
export PYTHONUNBUFFERED=1                                # ros2 topic hz through a pipe, killed by timeout: nothing is lost
pids=()
for topic in left/image_rect depth/image_rect; do
    (timeout $((14 * S)) ros2 topic hz /$NS/$topic | sed -n 's/^average rate: //p' | tail -1 > $R/hz-${topic%/*}.txt) & pids+=($!)
done
wait "${pids[@]}"
m[hz_left_image_rect]=$(cat $R/hz-left.txt); m[hz_depth_image_rect]=$(cat $R/hz-depth.txt)
echo "accept: left/image_rect ${m[hz_left_image_rect]} Hz, depth/image_rect ${m[hz_depth_image_rect]} Hz"
field() { local v= i; published "$1" || return 0
    for i in 1 2 3 4 5; do v=$(timeout $((30 * S)) ros2 topic echo --once --no-lost-messages --field "$2" "/$NS/$1" 2> /dev/null | grep -v "^WARNING" | head -1); [[ -n $v ]] && break; done
    printf '%s' "$v"; }
m[left_encoding]=$(field left/image_rect encoding); m[depth_encoding]=$(field depth/image_rect encoding)
m[left_size]=$(field left/image_rect width)x$(field left/image_rect height); m[depth_size]=$(field depth/image_rect width)x$(field depth/image_rect height)
m[frame_id]=$(field left/image_rect header.frame_id)
[[ ${m[left_encoding]} == mono8 && ${m[depth_encoding]} == 32FC1 && ${m[left_size]} == "${m[depth_size]}" && ${m[frame_id]} == ${NS}_left_optical_frame ]] \
    || fail "the topics disagree: ${m[left_encoding]} ${m[depth_encoding]} ${m[left_size]} ${m[depth_size]} ${m[frame_id]}"
awk -v a="${m[hz_left_image_rect]:-0}" -v b="${m[hz_depth_image_rect]:-0}" 'BEGIN { exit !(a > 1 && b > 1) }' || fail "left/image_rect or depth/image_rect is silent"
timeout $((20 * S)) ros2 topic echo --once --field status /diagnostics > $R/diagnostics.txt 2>&1 || fail "no /diagnostics"
kill -INT $launch; t0=$(now); timeout $((20 * S)) tail --pid=$launch -f /dev/null
m[stop_s]=$(awk -v a="$t0" -v b="$(now)" 'BEGIN { printf "%.1f", b - a }')
kill -0 $launch 2> /dev/null && { fail "the launch did not stop on SIGINT in $((20 * S)) s"; kill -KILL $launch; }
grep -l camera_node /proc/[0-9]*/comm 2> /dev/null && fail "a camera_node still runs"

# 5. remove: the files are those of before
apt-get remove -y -q $NAME $DNAME > $R/remove.log 2>&1 || fail "apt remove"
apt-get autoremove --purge -y -q > $R/autoremove.log 2>&1
snapshot > $R/files-after.txt
m[added]=$(comm -13 $R/files-before.txt $R/files-after.txt | wc -l); m[missing]=$(comm -23 $R/files-before.txt $R/files-after.txt | wc -l)
comm -3 $R/files-before.txt $R/files-after.txt > $R/files-diff.txt
dpkg-query -W -f='${Package}\n' | sort | comm -13 $R/packages-before.txt - > $R/packages-left.txt; m[packages_left]=$(wc -l < $R/packages-left.txt)
((m[added] == 0 && m[missing] == 0)) || { fail "files differ after remove: ${m[added]} added, ${m[missing]} missing"; head -20 $R/files-diff.txt >&2; }
[[ -z $(find $PREFIX -name '*depz*' 2> /dev/null) ]] || fail "depz files left under $PREFIX"
diff <(echo "$home_before") <(find /root -xdev -type f 2>/dev/null | sort) | grep '^>' | sed 's/^> //' > $R/home-new.txt   # info: what the run wrote into the user's home

# 6. lintian on the .deb (the container is no longer compared)
apt-get install -y -q lintian > $R/lintian-install.log 2>&1
lintian --tag-display-limit 0 "$DEB" "$DESC" > $R/lintian.txt 2>&1; lintian --tag-display-limit 0 --no-override "$DEB" "$DESC" > $R/lintian-no-override.txt 2>&1
for kind in E W; do
    m[lintian_${kind}]=$(grep -c "^$kind:" $R/lintian.txt)
    m[lintian_${kind}_no_override]=$(grep -c "^$kind:" $R/lintian-no-override.txt)
    m[lintian_${kind}_tags_no_override]=$(sed -n "s/^$kind: [^ ]*: \([^ ]*\).*/\1/p" $R/lintian-no-override.txt | sort -u | wc -l)
done
((m[lintian_E] == 0)) || { fail "lintian: ${m[lintian_E]} errors"; grep '^E:' $R/lintian.txt >&2; }

for k in "${!m[@]}"; do printf '%s\t%s\n' "$k" "${m[$k]}"; done > $R/measured.tsv
python3 - $R "${#fails[@]}" "${fails[@]}" <<'PY'
import json, sys
r, n, fails = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
def number(text):
    try:
        return float(text) if "." in text else int(text)
    except ValueError:
        return text
measured = dict((k, number(v)) for k, v in (line.rstrip("\n").split("\t", 1) for line in open(f"{r}/measured.tsv")))
doc = {"pass": n == 0, "fails": fails, **measured}
json.dump(doc, open(f"{r}/accept.json", "w"), indent=1)
print(json.dumps(doc))
sys.exit(1 if n else 0)
PY
