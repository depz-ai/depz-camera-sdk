// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// doctor: what is missing on this computer for the DEPZ camera, one line for each thing it looked
// at:
//
//   OK    what                       (a note after the dash, when there is one)
//   WARN  what  — the command that mends it
//   FAIL  what  — the command that mends it
//
// A FAIL stops the camera, a WARN only a part of what the package can do (a compression plugin, the
// GPU pack). The exit code is 0 when nothing FAILs, 1 otherwise. The program uses the SDK's public
// API (depz/depz.hpp), the ROS package index (plain files under AMENT_PREFIX_PATH) and the system's
// own files (/sys, /proc, /dev). It starts no stream (the SDK's scan reads each camera's identity
// and calibration, nothing more) and calls no network address: where newer versions are is only
// printed.
#include <grp.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <depz/depz.hpp>

#include "gpu_engine.hpp"

#ifndef DEPZ_CAMERA_PACKAGE_VERSION
#error "DEPZ_CAMERA_PACKAGE_VERSION is the <version> of package.xml: CMakeLists.txt defines it"
#endif

namespace
{

namespace fs = std::filesystem;

enum class Level { OK, WARN, FAIL };

struct Finding
{
  Level level;
  std::string what;
  std::string advice;  // WARN and FAIL: the command that mends it; OK: a note, or nothing
};
using Findings = std::vector<Finding>;

constexpr const char * kReleasesUrl = "https://github.com/depz-ai/depz-camera-sdk/releases";
// the vendor id of the udev rule (README, Camera access)
constexpr const char * kUsbVendorOfDepz = "1bcf";
constexpr const char * kReloadRules = "sudo udevadm control --reload-rules && sudo udevadm trigger";
// the oldest NVIDIA driver the GPU engine pack cuda13-bundled runs on (README, depth on the GPU)
constexpr int kOldestDriverOfTheGpuPack = 580;

void append(Findings & to, const Findings & more) {to.insert(to.end(), more.begin(), more.end());}

std::string environment(const char * name)
{
  const char * value = std::getenv(name);
  return value ? value : "";
}

std::vector<std::string> split(const std::string & text, char separator)
{
  std::vector<std::string> parts;
  std::stringstream stream(text);
  for (std::string part; std::getline(stream, part, separator); ) {
    if (!part.empty()) {parts.push_back(part);}}
  return parts;
}

// The file's text, "" when it cannot be read; without the trailing white space (the kernel's files
// end in a line break).
std::string read_text(const fs::path & file)
{
  std::ifstream stream(file);
  std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {text.pop_back();}
  return text;
}

bool path_exists(const fs::path & path)
{
  std::error_code ignored;
  return fs::exists(path, ignored);
}

// ---- versions -----------------------------------------------------------------------------------

// The package is built for one SDK and has that SDK's version; a library of another version found
// at run time (a second SDK on LD_LIBRARY_PATH, an old one left behind) makes the node and the
// library disagree about structures.
Finding versions(const std::string & ros_distro)
{
  const std::string package = DEPZ_CAMERA_PACKAGE_VERSION, library = depz::version();
  const std::string what = "versions: package " + package + ", SDK library " + library + ", ROS " +
    (ros_distro.empty() ? "(unknown)" : ros_distro);
  const std::string distro = ros_distro.empty() ? "<distro>" : ros_distro;
  if (package != library) {
    return {Level::FAIL, what + ": the package is the SDK's version",
      "sudo apt install --reinstall ros-" + distro +
      "-depz-camera   (from source: build the package again against the SDK " + package + ")"};
  }
  if (ros_distro.empty()) {
    return {Level::WARN, what,
      "source /opt/ros/<distro>/setup.bash   (ROS_DISTRO is not set: this terminal has no ROS)"};
  }
  return {Level::OK, what, ""};
}

// ---- cameras ------------------------------------------------------------------------------------

// The video nodes of DEPZ cameras: /sys/class/video4linux/videoN, whose USB device (the parent of
// the node's interface) has the vendor id of DEPZ, and that /dev has (a container shows its host's
// /sys and not its devices). Other cameras (a laptop's) are not ours to talk about.
std::vector<std::string> depz_video_nodes()
{
  std::vector<std::string> nodes;
  std::error_code ignored;
  for (const fs::directory_entry & entry :
    fs::directory_iterator("/sys/class/video4linux", ignored))
  {
    const fs::path interface = fs::canonical(entry.path() / "device", ignored);
    const std::string node = "/dev/" + entry.path().filename().string();
    if (!ignored && read_text(interface.parent_path() / "idVendor") == kUsbVendorOfDepz &&
      path_exists(node)) {nodes.push_back(node);}
  }
  // the directory's order is the file system's: a report must read the same each time
  std::sort(nodes.begin(), nodes.end());
  return nodes;
}

bool user_is_in_group(const char * group_name)
{
  const group * wanted = getgrnam(group_name);  // NOLINT(runtime/threadsafe_fn): one thread
  if (!wanted) {return false;}
  std::vector<gid_t> mine(static_cast<size_t>(getgroups(0, nullptr)));
  const int count = getgroups(static_cast<int>(mine.size()), mine.data());
  mine.resize(count < 0 ? 0 : static_cast<size_t>(count));
  mine.push_back(getegid());
  for (const gid_t group_id : mine) {
    if (group_id == wanted->gr_gid) {return true;}}
  return false;
}

// Where the package's rule (or the viewer installer's, the same file) can be: the distribution's
// folders, then the administrator's.
Finding udev_rule()
{
  for (const char * folder : {"/usr/lib/udev/rules.d", "/lib/udev/rules.d", "/etc/udev/rules.d"}) {
    if (path_exists(std::string(folder) + "/70-depz-camera.rules")) {
      return {Level::OK, std::string("udev rule: ") + folder + "/70-depz-camera.rules", ""};
    }
  }
  return {Level::WARN,
    "no udev rule 70-depz-camera.rules: a user who is not at the computer's screen may not open "
    "the camera",
    std::string("install the .deb, or write the rule of README 'Camera access', then ") +
    kReloadRules};
}

// A node the user cannot open is the commonest reason for no camera: the access is a file mode,
// which access(2) reads without opening the camera.
Findings node_access(const std::string & node)
{
  if (access(node.c_str(), R_OK | W_OK) == 0) {
    return {{Level::OK, node + ": you may open it", ""}};
  }
  const bool in_video_group = user_is_in_group("video");
  return {{Level::FAIL,
    node + ": no permission for this user" +
    (in_video_group ? " (the group video is yours: the rule has not run)" :
    " (you are not in the group video)"),
    in_video_group ? kReloadRules :
    "sudo usermod -aG video $USER   (then log in again; README 'Camera access')"}};
}

Findings no_camera(const std::vector<std::string> & nodes)
{
  Findings found{{Level::FAIL, "no camera: the SDK sees none",
    nodes.empty() ?
    "plug the camera in: `lsusb -d 1bcf:` must list it (another cable or port); "
    "README 'The node does not find the camera'"
    :
    "README 'The node does not find the camera'"}};
  for (const std::string & node : nodes) {
    append(found, node_access(node));
  }
  found.push_back(udev_rule());
  return found;
}

// A camera that the SDK lists and cannot use: its error code says why, and the README's section for
// it says what to do.
Finding refused_camera(
  const depz::CameraStatus & camera, const std::vector<std::string> & nodes)
{
  const std::string what = "camera " + camera.name + " " + camera.serial + " is refused: " +
    camera.message;
  if (camera.code == depz::ErrorCode::CAMERA_PERMISSION_DENIED) {
    return {Level::FAIL, what,
      "sudo usermod -aG video $USER, then log in again; or: " + std::string(kReloadRules)};
  }
  if (camera.code == depz::ErrorCode::CAMERA_BUSY) {
    // sudo: another user's program too
    std::string list = "sudo lsof";
    for (const std::string & node : nodes) {
      list += " " + node;
    }
    return {Level::FAIL, what,
      nodes.empty() ? "close the program that holds it" :
      "close the program that holds it: `" + list + "` names it"};
  }
  return {Level::FAIL, what, "README 'The SDK refuses the camera'"};
}

// The programs that have a camera's node open, from /proc/<pid>/fd: a camera has one owner, and the
// viewer, an SDK program or a second node of ours may be it. Only the processes of our own user can
// be looked into, which is who usually holds it.
Findings holders_of(const std::vector<std::string> & nodes)
{
  Findings found;
  std::error_code ignored;
  for (const fs::directory_entry & process : fs::directory_iterator("/proc", ignored)) {
    const std::string pid = process.path().filename().string();
    if (pid.find_first_not_of("0123456789") != std::string::npos ||
      pid == std::to_string(getpid()))
    {
      continue;
    }
    for (const fs::directory_entry & descriptor :
      fs::directory_iterator(process.path() / "fd", ignored))
    {
      const std::string target = fs::read_symlink(descriptor.path(), ignored).string();
      for (const std::string & node : nodes) {
        if (target == node) {
          found.push_back(
            {Level::WARN, node + " is open in " + read_text(
                process.path() / "comm") + " (pid " + pid + "): a camera has one owner",
              "close that program, or: kill " + pid});
        }
      }
    }
  }
  return found;
}

Findings cameras(const depz::Context & ctx)
{
  // no network: the calibration from the camera alone
  const std::vector<depz::CameraStatus> seen = depz::scan_cameras(ctx, /*web=*/ false);
  const std::vector<std::string> nodes = depz_video_nodes();
  Findings problems;
  std::string usable;
  for (const depz::CameraStatus & camera : seen) {
    if (camera.usable()) {
      usable += (usable.empty() ? "" : "; ") + camera.name + " " + camera.serial;
    } else {problems.push_back(refused_camera(camera, nodes));}
  }
  Findings found;
  if (!usable.empty()) {found.push_back({Level::OK, "cameras the SDK can use: " + usable, ""});}
  append(found, problems);
  if (seen.empty()) {append(found, no_camera(nodes));}
  append(found, holders_of(nodes));
  return found;
}

// ---- depth engines ------------------------------------------------------------------------------

// The NVIDIA driver a program here can use: its major version, 0 when its version cannot be read,
// -1 when there is none. A container that was given no GPU still reads the host kernel's
// /proc/driver/nvidia/version: the driver is usable only where its device node is too.
int nvidia_driver_major()
{
  std::ifstream file("/proc/driver/nvidia/version");
  std::string line;
  if (!path_exists("/dev/nvidiactl") || !std::getline(file, line)) {return -1;}
  // "NVRM version: NVIDIA UNIX Open Kernel Module for x86_64  595.99.02  Release Build ..."
  std::istringstream words(line.substr(std::min(line.find("Module"), line.size())));
  for (std::string word; words >> word; ) {
    if (std::isdigit(static_cast<unsigned char>(word.front())) && word.find('.') != word.npos) {
      return std::atoi(word.c_str());
    }
  }
  return 0;
}

// Without a GPU engine pack the node runs the classical matcher sgbm. With an NVIDIA GPU and its
// driver, the pack of the README gives neural depth: the SDK counts the pack as there when an
// engine of the class nvidia can run on this computer (describe_engines looks at files only). The
// pack is 1.5 GB: it is advised only where its driver is.
Findings depth_engines(const depz::Context & ctx)
{
  const int driver = nvidia_driver_major();
  const bool nvidia_gpu = driver >= 0;
  std::string runs;
  bool nvidia_engine_runs = false;
  for (const depz::EngineInfo & engine : depz::describe_engines(ctx)) {
    if (!engine.available) {continue;}
    if (!engine.explicit_only) {runs += (runs.empty() ? "" : ", ") + std::string(engine.slug);}
    nvidia_engine_runs = nvidia_engine_runs || engine.engine_class == DEPZ_ENGINE_CLASS_NVIDIA;
  }
  if (nvidia_gpu && !nvidia_engine_runs && !depz_ros2::kHasGpuPack) {
    return {{Level::WARN,
      "an NVIDIA GPU is here and no engine for it: depth runs on the classical matcher sgbm",
      depz_ros2::kGpuEngineAdvice}};
  }
  if (nvidia_gpu && !nvidia_engine_runs && driver > 0 && driver < kOldestDriverOfTheGpuPack) {
    return {{Level::WARN,
      "NVIDIA driver " + std::to_string(driver) + " is older than " +
      std::to_string(kOldestDriverOfTheGpuPack) +
      ", which the GPU engine pack needs: depth runs on the classical matcher sgbm",
      "a newer driver first (sudo ubuntu-drivers install, then restart), then the pack "
      "(README 'Optional: depth on the GPU')"}};
  }
  if (nvidia_gpu && !nvidia_engine_runs) {
    return {{Level::WARN,
      "an NVIDIA GPU is here and no GPU engine pack: depth runs on the classical matcher sgbm",
      "depz engines install cuda13-bundled --accept-license nvidia   "
      "(1.5 GB; README 'Optional: depth on the GPU')"}};
  }
  const std::optional<depz_ros2::GpuDepth> depth = depz_ros2::gpu_depth(ctx);
  return {{Level::OK, "depth engines the SDK runs: " + (runs.empty() ? std::string("none") : runs),
    depth ? "depth_model:=default is " + depth->model + " " + depth->variant + " on " +
    depth->engine : "no GPU engine runs: depth_model:=default is the classical matcher sgbm (a "
    "neural model would run on the CPU, about 1 frame a second)"}};
}

// ---- recalibration ------------------------------------------------------------------------------

// The node sets the recalibration itself (its parameter recalibration, README 'Recalibration'):
// DEPZ_RECALIBRATION, the SDK's own setting, is not read by it, so one that is set is said.
Finding recalibration()
{
  const std::string value = environment("DEPZ_RECALIBRATION");
  if (!value.empty()) {
    return {Level::WARN, "DEPZ_RECALIBRATION=" + value + " is not read by the node",
      "its parameter recalibration decides (off, memory, store; default memory); "
      "README 'Recalibration'"};
  }
  return {Level::OK, "recalibration: the node's parameter recalibration, default memory",
    "corrected while the node runs, never stored; README 'Recalibration'"};
}

// ---- ROS packages the driver can do without -----------------------------------------------------

struct OptionalPackage
{
  const char * name;        // the ROS package
  const char * apt_suffix;  // ros-<distro>-<this>: the apt package that has it
  const char * used_for;
};
constexpr OptionalPackage kOptionalPackages[] = {
  {"compressed_image_transport", "image-transport-plugins", "colour images as JPEG"},
  {"compressed_depth_image_transport", "image-transport-plugins", "depth as PNG over a slow link"},
  {"depth_image_proc", "depth-image-proc",
    "the point cloud of depz_cloud.launch.py, on another computer"},
  {"rviz2", "rviz2", "the RViz layout of the package"}};

// The ament index: each package installed under a prefix of AMENT_PREFIX_PATH has a file of its
// name in <prefix>/share/ament_index/resource_index/packages. {} when no prefix has the package.
fs::path ament_prefix_of(const std::string & package)
{
  for (const std::string & prefix : split(environment("AMENT_PREFIX_PATH"), ':')) {
    if (path_exists(fs::path(prefix) / "share/ament_index/resource_index/packages" / package)) {
      return prefix;
    }
  }
  return {};
}

// The text between <version> and </version> of the package's package.xml.
std::string installed_version(const fs::path & prefix, const std::string & package)
{
  const std::string xml = read_text(prefix / "share" / package / "package.xml");
  const size_t begin = xml.find("<version>"), end = xml.find("</version>");
  return begin == std::string::npos || end == std::string::npos ? "(version unknown)" : xml.substr(
    begin + 9, end - begin - 9);
}

// WARN, never FAIL: the driver works without all of them. The apt line names the distro this
// terminal has.
Findings ros_packages(const std::string & ros_distro)
{
  Findings found;
  for (const OptionalPackage & package : kOptionalPackages) {
    const fs::path prefix = ament_prefix_of(package.name);
    if (!prefix.empty()) {
      found.push_back(
        {Level::OK,
          std::string(package.name) + " " + installed_version(prefix, package.name), ""});
    } else {
      found.push_back(
        {Level::WARN, std::string(package.name) + " is not installed (" + package.used_for + ")",
          std::string(
            "sudo apt install ros-") + (ros_distro.empty() ? "<distro>" : ros_distro) + "-" +
          package.apt_suffix});
    }
  }
  return found;
}

// ---- the report ---------------------------------------------------------------------------------

int report(const Findings & found)
{
  int counts[3] = {0, 0, 0};
  for (const Finding & finding : found) {
    const int index = static_cast<int>(finding.level);
    counts[index]++;
    std::printf(
      "%-4s  %s%s%s\n",
      finding.level == Level::OK ? "OK" : finding.level == Level::WARN ? "WARN" : "FAIL",
      finding.what.c_str(),
      finding.advice.empty() ? "" : "  — ", finding.advice.c_str());
  }
  std::printf("doctor: %d OK, %d WARN, %d FAIL\n", counts[0], counts[1], counts[2]);
  return counts[static_cast<int>(Level::FAIL)] ? 1 : 0;
}

}  // namespace

int main()
{
  const std::string ros_distro = environment("ROS_DISTRO");
  Findings found{versions(ros_distro)};
  try {
    const depz::Settings settings = depz::config_from_env();
    const depz::Context ctx = depz::Context::create(&settings);
    append(found, cameras(ctx));
    append(found, depth_engines(ctx));
    found.push_back(recalibration());
  } catch (const depz::DepzError & error) {
    found.push_back(
      {Level::FAIL, std::string(
          "the SDK does not start: ") + error.what(),
        "the message names what it refused (a DEPZ_* variable?); if its files are damaged: "
        "sudo apt install --reinstall ros-" +
        (ros_distro.empty() ? "<distro>" : ros_distro) + "-depz-camera"});
  }
  append(found, ros_packages(ros_distro));
  found.push_back(
    {Level::OK, std::string("releases: this is SDK ") + depz::version(),
      std::string("newer versions: ") + kReleasesUrl + " (doctor makes no network call)"});
  return report(found);
}
