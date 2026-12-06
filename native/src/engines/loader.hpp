// SPDX-License-Identifier: Apache-2.0
//
// The engine loader of libdepz_inference: finds the SDK's engine plugins and
// the components (vendor runtimes) they need, and says, in two levels, whether
// an engine runs here (contracts/sdk/porting.md, "Engines"):
//   - installed: the plugin is there and matches this SDK, the component's files
//     are there and its version is read from the library file. Nothing of the
//     vendor is loaded; describe_engines stops here.
//   - usable: the component's libraries preloaded by absolute path, in the
//     manifest's order, the plugin's init (the runtime's API), the engine's
//     vtable. depz_engine_probe or the first open; cached per process.
// A plugin linked to its runtime (a C++ API: MNN; the pack's plugin_links_runtime) is
// loaded only at the usable level, after its runtime is preloaded: describe only looks
// for its file. At most one ONNX Runtime per process: the onnx engines share the flavour
// chosen first (the most capable installed one). Internal.
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "engines/manifest.hpp"
#include "engines/plugin_name.hpp"
#include "inference/objects.hpp"

namespace depz::engines {

// ---- one ONNX Runtime per process ------------------------------------------------

struct OrtCandidate {
  std::string component;  // "ort-cpu"
  int rank = 0;           // flavour_rank: higher is more capable
  std::vector<std::string> serves;  // on this platform (Component::serves_on)
};

// The reference's reason for an onnx engine no installed ONNX Runtime build offers on this
// host (registry._unavailable_reason: ONNX Runtime's providers lack it).
std::string ort_does_not_offer(const std::string &slug);
// What ort_does_not_offer adds for a pip folder whose ONNX Runtime library replaced another
// build's (the reference's registry.ort_distributions): " (installed by onnxruntime-directml over
// onnxruntime-gpu)"; "" when no other onnxruntime* RECORD lists the file, or none owns it.
std::string ort_replaced_note(const std::string &library);

// The ONNX Runtime component that serves `slug` in this process: the loaded one
// when one is loaded, else the most capable installed one. "" when none can,
// with why: ort_does_not_offer(slug) when the build this process takes (or every installed
// one) does not offer it, "another ONNX Runtime build is loaded" when an installed build
// would but another is loaded; "" when none is installed.
std::string resolve_ort_flavour(const std::vector<OrtCandidate> &installed, const std::string &loaded,
                                const std::string &slug, std::string *why);

// ---- the loader -------------------------------------------------------------------

struct LoaderConfig {
  const Manifest *manifest = nullptr;  // nullptr: the SDK's own
  // The SDK's own plugin folder(s), searched first; empty: default_plugin_dirs(the platform,
  // sdk_plugin_dir()).
  std::vector<std::string> sdk_plugin_dirs;
  // An app's native library folder(s), searched for a component after the added paths and
  // DEPZ_ENGINE_PATH, before the shared directory (an Android app bundles its runtime: engines.json
  // delivery "app"); unset: default_app_lib_dirs(the platform, sdk_plugin_dir()).
  std::vector<std::string> app_lib_dirs;
  bool app_lib_dirs_set = false;
  // Plugin folders a caller adds explicitly (the tests); our own valid plugin wins over them.
  std::vector<std::string> extra_plugin_dirs;
  // Whether the process is privileged (setuid, AT_SECURE): DEPZ_ENGINE_PATH is then ignored.
  std::function<bool()> privileged;
  std::function<const char *(const char *)> getenv;  // nullptr: std::getenv
  std::string shared_dir;                             // "" : shared_engines_dir()
  bool shared_dir_set = false;
  std::string platform;  // "" : this host
};

// Where a component was found.
struct ComponentLocation {
  std::string dir;                   // absolute folder
  std::string library;               // absolute path of the library whose version was read
  std::vector<std::string> preload;  // absolute paths, in order
  std::string version;
  bool pinned = false, untested = false;
  // dir "": none accepted; a runtime found whose version is outside the accepted range
  // (below runtime_versions.min, or at or above .below), the first such one.
  std::string refused_version, refused_library;
  // A bundled runtime (the row's source "bundled") whose folder beside the plugins lacks a
  // file: the path looked for.
  std::string bundled_missing;
};

// The state of one engine of the packs (installed level, then usable).
// EngineInfo.runtime_version's form: the leading numbers of a runtime's version, at most three
// ("10.3.0.30" -> "10.3.0", "1.26.0.dev1" -> "1.26.0"); a text without a leading number as it is
// (the reference's registry.runtime_version_form; contracts/engines/runtime_version_vectors.json).
// What the SDK decides by (untested, the runtime's minimum) keeps the full version.
std::string runtime_version_form(const std::string &version);

// The pip distribution whose RECORD lists a library in a pip folder with the hash of the file
// there now ("onnxruntime_gpu"), "" when none says (loader.cpp); its version in *version
// ("1.23.2", from the dist-info's name). Only the dist-infos whose canonical name starts with
// `prefix` ("onnxruntime") are read; the name returned is canonical (canonical_distribution_name).
// *replaced: the other distributions there whose RECORD lists the library with another hash (their
// file replaced by the owner's: onnxruntime-directml installed over onnxruntime-gpu), sorted.
std::string pip_distribution_of(const std::string &library, std::string *version = nullptr,
                                const std::string &prefix = "", std::vector<std::string> *replaced = nullptr);
// A distribution's name as PEP 503 compares it, '_' the one separator: lower case, every run of
// '-', '_', '.' one '_' ("ONNXRuntime-GPU" -> "onnxruntime_gpu").
std::string canonical_distribution_name(const std::string &name);

struct EngineState {
  std::string slug, kind, pack;
  bool installed = false;
  int usable = -1;     // -1 not probed, 0, 1
  std::string reason;  // "" when nothing is in the way
  nlohmann::json details = nlohmann::json::object();
  std::string runtime_version;  // runtime_version_form of the runtime's version
  bool untested = false;
};

class Loader {
 public:
  explicit Loader(LoaderConfig cfg);
  static Loader &process();  // the process's (libdepz_inference's)

  const Manifest &manifest() const { return m_; }

  void add_search_path(const std::string &dir);
  // The folders searched for components, in order (paths added, DEPZ_ENGINE_PATH
  // unless privileged, the app's library folder on Android, the shared engines directory).
  std::vector<std::string> search_dirs() const;

  // The engines the packs serve, in the manifest's order (order_arm on ARM).
  std::vector<std::string> engines() const;
  // An engine of the SDK's: one a pack serves, or one left out on purpose (native_unpacked).
  bool is_sdk_engine(const std::string &slug) const {
    return m_.pack_of_engine(slug) != nullptr || m_.unpacked_reason(slug) != nullptr;
  }

  EngineState describe(const std::string &slug);  // installed level only: loads no vendor library
  EngineState probe(const std::string &slug);     // usable level (cached)
  // The engine to open (probes first); throws EngineError unavailable with the reason.
  std::shared_ptr<DepzEngine> engine(const std::string &slug);

  // The warnings a kind's plugin noted on this thread (depz_engine_plugin_take_warning), taken:
  // what an open went on without, for the caller's log; none from a plugin without the export.
  std::vector<std::string> take_warnings(const std::string &kind);

  // The vendor components this process has loaded: name -> folder (the tests).
  std::map<std::string, std::string> loaded_components() const;

  // Finds a component (dir "" when not there): the file its override_env names when set
  // (that one only); else the search folders, in order; else the manifest's system_paths.
  ComponentLocation find_component(const Component &c) const;

 private:
  struct Plugin {
    bool looked = false, valid = false;
    std::string path, reason;
    nlohmann::json details = nlohmann::json::object();
    void *handle = nullptr;
    void *init = nullptr, *engine = nullptr;
    void *host_check = nullptr;  // optional (depz_engine_plugin_host_check)
    void *take_warning = nullptr;  // optional (depz_engine_plugin_take_warning)
  };
  struct Loaded {
    std::string dir, version;
    bool initialised = false;
    std::string init_error;
    nlohmann::json init_details;
  };

  // A component a runtime needs that is not the runtime itself (CUDA, cuDNN), where it was found.
  struct Dependency {
    const Component *component;
    ComponentLocation location;
  };

  Plugin &plugin_locked(const std::string &kind);
  // The path of a plugin's file, loading nothing; "" with why when there is none.
  std::string plugin_file_locked(const std::string &kind, std::string *why, nlohmann::json *details) const;
  // The engine's state through the pack that serves it here (of several, the installed one
  // carrying the most components); deps: the pack's other components, in its order.
  EngineState describe_locked(const std::string &slug, const Pack *&pack, const Component *&comp,
                              ComponentLocation &loc, std::vector<Dependency> *deps);
  EngineState describe_pack_locked(const std::string &slug, const Pack *pack, const Component *&comp,
                                   ComponentLocation &loc, std::vector<Dependency> &deps);
  std::vector<OrtCandidate> installed_orts_locked() const;
  // An installed component's version: the loaded one's, else what is found.
  std::string runtime_version_of_locked(const std::string &component) const;
  std::string override_file(const Component &c) const;  // "" when none or privileged

  LoaderConfig cfg_;
  const Manifest &m_;
  std::string platform_;
  mutable std::recursive_mutex mutex_;  // recursive: the locked paths read search_dirs()
  std::vector<std::string> added_;
  std::map<std::string, Plugin> plugins_;
  std::map<std::string, Loaded> loaded_;  // component name -> what is loaded
  std::string ort_loaded_;                // the ONNX Runtime component of this process
  std::map<std::string, EngineState> probed_;
  std::map<std::string, std::shared_ptr<DepzEngine>> engines_;
};

// Whether this process is privileged: AT_SECURE (setuid, setgid, capabilities), or
// real and effective ids that differ.
bool process_is_privileged();

// The SDK's own plugin folder: <folder of libdepz_inference>/depz-engines.
std::string sdk_plugin_dir();

// The plugin folders of a platform, ours first: plugin_dir; on Android (platform "android-*")
// also its parent, the folder of libdepz_inference, because an APK installs every native library
// into one flat folder (lib<name>.so only, no subfolders).
std::vector<std::string> default_plugin_dirs(const std::string &platform, const std::string &plugin_dir);
// The app's library folders searched for a component: on Android the parent of plugin_dir (the
// APK's native library folder, where an app bundles its runtime); elsewhere none.
std::vector<std::string> default_app_lib_dirs(const std::string &platform, const std::string &plugin_dir);

// The version a runtime's file names (its ELF version definition or the manifest's
// marker), read without loading it; "" when it names none.
std::string file_version(const Component &c, const std::string &library);

}  // namespace depz::engines
