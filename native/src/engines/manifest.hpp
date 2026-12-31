// SPDX-License-Identifier: Apache-2.0
//
// The engine manifest (contracts/models/engines.json: packs, components; the
// generated copy engine_manifest.inc): what the fetcher installs and what the
// loader looks for. Internal.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace depz::engines {

// One component (vendor runtime) file for one platform.
struct ComponentFile {
  std::string platform;  // "linux-x86_64"
  // The version this platform's file holds when not the component's (NVIDIA publishes some
  // libraries for Windows at another patch version); "" : the component's `version`.
  std::string version;
  std::string url, sha256;
  uint64_t size = 0, disk_size = 0;
  std::vector<std::string> files;    // globs of archive members to keep
  std::string strip;                 // prefix taken off them
  // "zip" (default: a wheel; the files globs are extracted) or "file" (the download is
  // the library itself, kept as `library`: Rockchip's librknnrt.so).
  std::string format = "zip";
  std::string library;               // the file whose version symbol is read
  // A file whose read-only data holds the vendor's build string "<version>-<build>-<commit>"
  // (OpenVINO: no ELF version definitions); "" : the version comes from `library`.
  std::string version_file;
  std::vector<std::string> preload;  // loaded in this order, by absolute path
  // Files kept only for the GPU generations the host has ("sm120": compute capability 12.0;
  // TensorRT's builder resources): their globs and the bytes they keep. Not in disk_size.
  struct GpuFiles {
    std::vector<std::string> files;
    uint64_t disk_size = 0;
  };
  std::map<std::string, GpuFiles> gpu_sm;
  std::string arch, glibc_min, macos_min;
  bool untested = false;  // this platform's row was never run (the engine says so: untested)
  // Absolute paths where the system may hold the library (searched after every engines
  // directory): only for runtimes that are system libraries (librknnrt, a board image's).
  std::vector<std::string> system_paths;
  // "download": the fetcher installs `url` into the engines directory. "bundled": the
  // runtime ships inside the SDK package, beside the plugins in <plugins>/<name>-<version>/
  // (Component::bundled_dir); no url, nothing to download or pack; sha256 and size are
  // `library`'s, `files` what that folder holds.
  // "system": the runtime is the operating system's (JetPack's TensorRT on a Jetson): no url,
  // no hash, nothing to download; found only at `system_paths`, its `preload` files beside it,
  // installed with the system's own package manager (`system_package` says which).
  std::string source = "download";
  bool bundled() const { return source == "bundled"; }
  bool system() const { return source == "system"; }
  std::string system_package;  // a system row: what provides it ("JetPack (tensorrt-libs)")
  // The lowest runtime version this platform accepts when not the component's
  // runtime_versions.min (a system runtime older than the pinned line: JetPack 6's TensorRT
  // 10.3); "" : the component's.
  std::string runtime_min;
  // The engines this platform's build offers when not the component's `serves` (ONNX Runtime
  // has its CoreML provider only in its Apple builds); empty: the component's.
  std::vector<std::string> serves;
  // The first runtime version this platform refuses when not the component's
  // runtime_versions.below: one system runtime line per CUDA major on a Jetson (JetPack 6's
  // TensorRT 10.3 on CUDA 12, JetPack 7's on CUDA 13); "" : the component's.
  std::string runtime_below;
};

struct Component {
  std::string name;  // "ort-cpu"
  std::string kind;  // "onnx"
  std::string ort_flavour;
  int flavour_rank = 0;
  std::vector<std::string> serves;  // engine slugs
  std::string version, min_version, max_tested;
  // runtime_versions.below: the first version refused ("" : none), and why.
  std::string below, below_reason;
  std::string version_definition;  // "VERS_": the library's ELF version definition before the version
  // How the version appears in the files' names ("2621" for OpenVINO 2026.2.1: libopenvino.so.2621);
  // "" : as `version` ("libonnxruntime.so.1.26.0").
  std::string version_tag;
  // Or: the prefix of a dynamic symbol whose name holds the version, its parts joined by '_'
  // ("tensorrt_version_" of tensorrt_version_10_16_1_11: TensorRT). Read from the file.
  std::string version_symbol;
  // Or: the text before the version in the library's bytes ("librknnrt version: "), for a
  // runtime with no ELF version definition. Read from the file; nothing is loaded.
  std::string version_marker;
  // An environment variable naming the library file to use instead of any search (the
  // reference's DEPZ_RKNN_RUNTIME); ignored in a privileged process, as DEPZ_ENGINE_PATH.
  std::string override_env;
  std::string licence_id, licence_url;
  bool licence_acceptance = false;
  std::map<std::string, ComponentFile> platforms;

  const ComponentFile *for_platform(const std::string &p) const {
    auto it = platforms.find(p);
    return it == platforms.end() ? nullptr : &it->second;
  }
  // The lowest version accepted on a platform: the row's runtime_min, else runtime_versions.min.
  const std::string &min_for(const ComponentFile *f) const {
    return f != nullptr && !f->runtime_min.empty() ? f->runtime_min : min_version;
  }
  // The first version refused on a platform: the row's runtime_below, else runtime_versions.below.
  const std::string &below_for(const ComponentFile *f) const {
    return f != nullptr && !f->runtime_below.empty() ? f->runtime_below : below;
  }
  // The pinned version of a platform's file: the row's own, else the component's.
  const std::string &version_of(const ComponentFile *f) const {
    return f != nullptr && !f->version.empty() ? f->version : version;
  }
  // The engines a platform's build offers: the row's serves, else the component's.
  const std::vector<std::string> &serves_on(const ComponentFile *f) const {
    return f != nullptr && !f->serves.empty() ? f->serves : serves;
  }
  // "<name>-<version>-<sha256[:16]>": its directory under _runtimes/.
  std::string dir_name(const ComponentFile &f) const {
    return name + "-" + version_of(&f) + "-" + f.sha256.substr(0, 16);
  }
  // "<name>-<version>": a bundled runtime's folder beside the SDK's plugins.
  std::string bundled_dir(const ComponentFile &f) const { return name + "-" + version_of(&f); }
};

struct Pack {
  std::string name;    // "cpu"
  std::string plugin;  // the engine kind: "onnx"
  // The build of the kind's plugin this pack loads when not the kind's own: "tensorrt11"
  // (libdepz_engine_tensorrt11, the tensorrt plugin compiled against TensorRT 11's headers);
  // "": the kind's (libdepz_engine_<plugin>).
  std::string plugin_build;
  const std::string &plugin_file() const { return plugin_build.empty() ? plugin : plugin_build; }
  std::vector<std::string> engines;
  std::vector<std::string> components;
  // The plugin is linked to its runtime (a C++ API: MNN): it is loaded only
  // after the runtime is preloaded (depz_engine_probe), never by describe.
  bool plugin_links_runtime = false;
  // The CUDA major its engines run on (engines.json packs[].cuda; 0: none): its engines need
  // the NVIDIA driver, and a pack without the line's libraries (a lean cudaNN pack) needs the
  // system's (cuda_lines probe_libs).
  int cuda = 0;
};

struct Manifest {
  std::vector<std::string> order, order_arm, explicit_only, hidden;
  std::map<std::string, std::vector<std::string>> precisions;  // engine kind (or slug) -> what it computes in
  std::map<std::string, std::vector<std::string>> options;     // engine kind -> the options it takes (engines.json)
  std::map<std::string, int32_t> class_ids;                    // engines.json engine_classes: name -> frozen id
  std::map<std::string, std::string> engine_class;             // engines.json engine_class: engine -> class name
  std::vector<Pack> packs;
  std::vector<Component> components;
  // engines.json native_unpacked: an engine of the SDK no pack serves, left out on purpose,
  // -> the reason a client gives (described unavailable with it; naming it is unavailable).
  std::map<std::string, std::string> unpacked;
  // engines.json cuda_lines: CUDA major -> OS ("linux", "windows") -> the libraries whose
  // presence says the line's runtime is there (probe_libs).
  std::map<int, std::map<std::string, std::vector<std::string>>> cuda_probe_libs;
  // cuda_lines: CUDA major -> OS -> the line's oldest driver ("580.65"; min_driver), and the
  // default line (the one whose TensorRT pack runs on an older driver).
  std::map<int, std::map<std::string, std::string>> cuda_min_driver;
  // cuda_lines: CUDA major -> the first onnxruntime-gpu 1.x minor built against it
  // (first_ort_minor: the line of an ONNX Runtime found, as the onnx plugin's cuda_line_of).
  std::map<int, int> cuda_first_ort_minor;
  int cuda_default = 0;
  // engines.json engine_runtime_min: an engine that needs a newer runtime than its kind's
  // minimum (onnx-coreml: ONNX Runtime 1.24) -> that version and the reason.
  struct RuntimeMin {
    std::string version, reason;
  };
  std::map<std::string, RuntimeMin> runtime_min;
  // engines.json engine_platform_unoffered: an engine the SDK offers on no pack of some platforms
  // (onnx-cuda on linux-aarch64) -> those platforms and the reason a client gives there, when the
  // engine is not available anyway (describe_engines; naming it is unavailable with it).
  struct Unoffered {
    std::vector<std::string> platforms;
    std::string reason;
  };
  std::map<std::string, Unoffered> platform_unoffered;
  // engines.json engine_needs_device: an engine -> the sign its hardware gives on this computer (one of
  // the three), and the reason while neither the sign nor the engine's pack is there.
  struct NeedsDevice {
    std::string device_tree;            // a /proc/device-tree/compatible text begins with it
    bool nvidia_driver = false;         // the NVIDIA driver's library
    std::string pci_vendor, pci_class;  // "0x1002", "0x03": /sys/bus/pci/devices
    std::string reason;
  };
  std::map<std::string, NeedsDevice> needs_device;

  const Pack *pack(const std::string &name) const;
  const Component *component(const std::string &name) const;
  // The pack that serves an engine slug, or nullptr. A device number after the
  // engine's slug ("openvino-GPU.1") is the engine's ("openvino-GPU").
  const Pack *pack_of_engine(const std::string &slug) const;
  // engines.json explicit_only / hidden, of a slug or its engine ("openvino-GPU.1": "openvino-GPU"),
  // as the reference's describe_engines (EngineInfo.explicit_only, .hidden).
  bool is_explicit_only(const std::string &slug) const;
  bool is_hidden(const std::string &slug) const;
  // engines.json engine_class of a slug's engine, as its frozen id (depz_engine_class_t);
  // an engine it does not name is "cpu" (the reference's classify_engine).
  int32_t class_of(const std::string &slug) const;
  // What an engine computes in (EngineInfo.precisions), comma-separated, as the reference's
  // registry._precisions: a TensorRT engine its slug's own precision ("tensorrt-fp16": "fp16"),
  // an engine with precisions of its own (engines.json provider_options: onnx-coreml-npu) those,
  // any other engine its kind's (engines.json engines[].precisions: onnx "fp32,tf32").
  std::string precisions_of(const std::string &kind, const std::string &slug) const;
  // Every pack that serves it (cuda12 and cuda12-bundled both serve onnx-cuda).
  std::vector<const Pack *> packs_of_engine(const std::string &slug) const;
  // The reason an engine is left out (native_unpacked), or nullptr when it is not.
  const std::string *unpacked_reason(const std::string &slug) const;
  // The reason an engine is not offered on a platform (engine_platform_unoffered), or nullptr.
  const std::string *platform_unoffered_reason(const std::string &slug, const std::string &platform) const;
  // That reason on `platform` ("linux-aarch64"): each '{packs:<engine>}' in it is the packs that
  // serve <engine> there (every component of the pack has a file for the platform), "the a, b or
  // c pack", else "no pack for this platform". "" when the engine is not left out.
  std::string unpacked_reason_on(const std::string &slug, const std::string &platform) const;
  // The packs serving `engine` on `platform`, in name order.
  std::vector<std::string> packs_on(const std::string &engine, const std::string &platform) const;

  // The SDK's own manifest (engine_manifest.inc).
  static const Manifest &builtin();
  // A manifest from JSON text (the tests' own); throws EngineError on a malformed one.
  static Manifest parse(const std::string &json);
};

// This host's platform name ("linux-x86_64", "macos-arm64", "windows-amd64", ...).
std::string host_platform();

// "openvino-GPU.1" -> "openvino-GPU": a device number taken off; any other slug as it is.
std::string engine_base_slug(const std::string &slug);

// Dotted versions compared numerically: -1, 0, 1. "1.26.0" < "1.100".
int compare_versions(const std::string &a, const std::string &b);

// Why this host cannot run a component file ("" when it can): platform, arch, glibc. macos_min is
// recorded, not checked.
// glibc: the version this process runs on (the test passes its own).
std::string host_refusal(const ComponentFile &f, const std::string &host_platform_name,
                         const std::string &glibc_version);
std::string running_glibc_version();  // "" when not glibc

}  // namespace depz::engines
