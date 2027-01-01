// SPDX-License-Identifier: Apache-2.0
//
// The fetcher: installs the engine packs' components (vendor runtimes) into
// an engines directory - `depz engines list | install | verify | prune | pack
// | install --from` and the same C functions (depz_engines_*). Internal.
//
// <engines>/
//   _runtimes/<name>-<version>-<sha256[:16]>/   a component: immutable, its files and
//                                               .depz-component.json (what it holds, hashes)
//   _refs/<ref id>.json                         an SDK install's components (prune keeps them)
//   _downloads/<sha256>.part                    a download in progress (resumed)
//   _tmp/                                       extraction, renamed into _runtimes/ when checked
//   .lock                                       held (flock) by every change
#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/progress.hpp"
#include "engines/manifest.hpp"
#include "engines/sha256.hpp"

namespace depz::engines {

// The name of a component's record in its folder.
inline constexpr const char *kComponentRecord = ".depz-component.json";

// The waits between the tries of one download: 6 tries in about a minute.
inline const std::vector<int> kDownloadRetryDelaysMs = {2000, 4000, 8000, 16000, 30000};
// The retry wait's slice: progress (a cancel) is asked this often while waiting.
inline constexpr std::chrono::milliseconds kRetryWaitSlice{100};

// Whether a failed try of an http(s) download is worth another (a resume): the network or the
// server's state (no status, a transfer cut after a good status, 408, 429, 5xx), not the file
// or the request (other 4xx, a server that
// ignores the Range, a file:// mirror).
bool download_retryable(const std::string &url, const nlohmann::json &details, const std::string &message);

struct FetcherConfig {
  std::string engines_dir;   // "" : the shared engines directory
  std::string index_mirror;  // "" : DEPZ_ENGINE_INDEX, else the manifest's URLs
  std::string platform;      // "" : this host
  std::vector<std::string> accepted_licences;
  std::string ref_id;  // "" : depz-native-<version>
  const Manifest *manifest = nullptr;  // nullptr: Manifest::builtin()
  // Tests: the glibc this host has (unset: the running one).
  std::string glibc_override;
  bool glibc_overridden = false;
  // Tests: the NVIDIA GPU generations this host has ("sm120"; nullopt: unknown) in place of
  // asking the driver (gpu_generations.hpp), which only an install of a component with
  // per-generation files (gpu_sm) does.
  std::optional<std::vector<std::string>> gpu_generations_override;
  bool gpu_generations_overridden = false;
  // false: a lock held by another process gives DEPZ_E_BUSY instead of waiting.
  bool wait_for_lock = true;
  // Where the SDK's bundled runtimes are (<dir>/<name>-<version>/); empty: beside the SDK's
  // plugins (sdk_plugin_dir()).
  std::vector<std::string> bundled_dirs;
  // Who hears of an install, an install --from and a pack (DEPZ_PROGRESS_STEP_ENGINES) and may stop it.
  progress::Listener listener;
  // An http(s) download that fails on the way (no answer in time, a connection cut or
  // refused, a 5xx, 408 or 429) is tried again from where it stopped (a Range request),
  // after each of these waits in turn; then it fails with download_failed (its .part stays:
  // the next install resumes it). Tests: shorter waits.
  std::vector<int> retry_delays_ms = kDownloadRetryDelaysMs;
};

// What a fetcher did (the tests count it).
struct FetchStats {
  uint64_t bytes_downloaded = 0;  // bytes received from the URLs (a resume receives only the rest)
  uint64_t resumed_from = 0;      // the bytes of the last .part that was resumed
  size_t download_retries = 0;    // the tries of a download after its first (each a resume)
  size_t components_installed = 0, components_present = 0;
  size_t downloads_removed = 0;  // completed downloads prune deleted
};

class Fetcher {
 public:
  explicit Fetcher(FetcherConfig cfg);

  const std::string &engines_dir() const { return dir_; }
  const std::string &platform() const { return platform_; }

  nlohmann::json list() const;
  void install(const std::vector<std::string> &packs);
  void pack(const std::vector<std::string> &packs, const std::string &archive_path);
  void install_from(const std::string &archive_path);
  size_t verify();  // the files hashed; throws io_error with {"mismatched": [...]}
  size_t prune();   // the components removed (and every completed download: stats().downloads_removed)

  const FetchStats &stats() const { return stats_; }

 private:
  struct Planned {
    const Component *component;
    const ComponentFile *file;
  };
  // The files to download for the packs. A bundled runtime (it ships with the SDK) is never
  // planned: for this host its file must be there (else not_found), for another nothing.
  std::vector<Planned> plan(const std::vector<std::string> &packs, bool for_this_host) const;
  // A bundled runtime's library in bundled_dirs, or "" when no folder holds all its files.
  std::string bundled_library(const Component &c, const ComponentFile &f) const;
  // The system's runtime for a system row: the first of its system_paths that is a file.
  struct SystemRuntime {
    std::string library, version;  // "" : none there
    bool accepted = false;         // whole and of the row's versions, as the loader takes it
  };
  SystemRuntime system_runtime(const Component &c, const ComponentFile &f) const;
  // Downloads one file into downloads_dir (resuming), checks it; returns its path.
  std::string download(const ComponentFile &f, const std::string &downloads_dir);
  // Extracts a checked archive into <root>/_runtimes/<dir> through <root>/_tmp: the row's
  // files and those of the GPU generations `gpu` (keys of its gpu_sm).
  void extract_component(const Component &c, const ComponentFile &f, const std::string &archive,
                         const std::string &root, const std::vector<std::string> &gpu);
  // Adds the files of more GPU generations to an installed component (its record updated).
  void add_gpu_files(const Component &c, const ComponentFile &f, const std::string &archive,
                     const std::vector<std::string> &gpu);
  // The gpu_sm keys of a row this host keeps (none when the row has none); asks the
  // driver once per fetcher, only here.
  std::vector<std::string> gpu_to_keep(const ComponentFile &f);
  // The keys an installed component lacks of `keep` (its record's gpu_sm).
  std::vector<std::string> gpu_missing(const Component &c, const ComponentFile &f, const std::vector<std::string> &keep) const;
  // Installs what is missing of the planned files, each from archive_of(it), and writes the ref file.
  void place(const std::vector<Planned> &planned, const std::function<std::string(const Planned &)> &archive_of,
             bool remove_archives);
  // What a wait for the folder's lock tells; empty when nobody listens.
  std::function<void()> waiting();
  void write_ref(const std::vector<std::string> &component_dirs);
  // The step's next file (its first begins the step); throws aborted.
  void tell_file(const std::string &name, size_t item, size_t items);
  void tell_detail(depz_progress_detail detail);
  // Asks every progress::kPieceBytes; lazily: begins the step for `name`, checking, when none is begun.
  OnBytes asking(const std::string &name = "");
  [[noreturn]] void stopped() const;
  std::string url_of(const ComponentFile &f) const;

  FetcherConfig cfg_;
  const Manifest &m_;
  std::string dir_, platform_, ref_id_;
  FetchStats stats_;
  progress::Teller tell_;
  std::optional<std::optional<std::vector<std::string>>> host_gpu_;  // asked once
};

// The shared engines directory of this user (~/.local/share/depz/engines;
// $XDG_DATA_HOME/depz/engines; %LOCALAPPDATA%\depz\engines).
std::string shared_engines_dir();

// Integrity of an installed component (engines.json integrity_about; F-arm-pi5-01): its files
// as its record (kComponentRecord "files": relative path -> SHA-256 as unpacked) says. A file is
// hashed once per (size, modification time in ns since the Unix epoch): kept for the process and
// in the folder's kVerifiedRecord ({rel: {size, mtime_ns, sha256}}) for the next processes; the
// install writes it for what it unpacked. A replacement that keeps both is trusted (verify hashes
// every file again).
inline constexpr const char *kVerifiedRecord = ".depz-verified.json";

// While one lives, this thread writes no such record (depz_check writes nothing): what it hashed is
// remembered by the process alone.
class KeepsNoRecord {
 public:
  KeepsNoRecord();
  ~KeepsNoRecord();
  KeepsNoRecord(const KeepsNoRecord &) = delete;
  KeepsNoRecord &operator=(const KeepsNoRecord &) = delete;
};

// The files of `rels` (all of the record's when empty) in the component folder `dir` whose bytes
// are not the record's: missing, cut short, replaced. A file the record does not list is not checked.
std::vector<std::string> damaged_runtime_files(const std::filesystem::path &dir, const nlohmann::json &rec,
                                               const std::vector<std::string> &rels, const OnBytes &on_bytes = {});

// After an install: the stamps of the component's files with the SHA-256 its record has for them.
void record_verified(const std::filesystem::path &dir);

// Splits "a,b, c" into its non-empty items.
std::vector<std::string> split_list(const std::string &s, char sep = ',');

}  // namespace depz::engines
