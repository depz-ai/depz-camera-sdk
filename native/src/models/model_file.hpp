// SPDX-License-Identifier: Apache-2.0
//
// Model files: one file a model needs and how it gets into the cache - the
// registry slug resolved to a URL, the download checked against its size and
// SHA-256, the ZIP member extracted, the <file>.meta.json sidecar, a lock per
// file across processes. The reference's inference/model_file.py and
// inference/_download.py (open), on the native SDK's one HTTP stack
// (net/http.hpp: file:// of ours, https through the system's libcurl).
// Internal.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace depz::models {

struct ModelFile {
  std::string slug;      // the model registry's id
  std::string filename;  // the file in its cache folder (the extracted member's name for a ZIP)
  std::optional<std::string> sha256;
  std::optional<uint64_t> size_bytes;
  std::optional<std::string> archive_member;  // the download is a ZIP: this member is the file
  std::optional<std::string> archive_sha256;  // the ZIP itself, checked before anything is extracted
};

// Bytes done and total (total < 0: unknown); false cancels (aborted).
using DownloadProgress = std::function<bool(int64_t done, int64_t total)>;
// Where the records of a download go (a depz_log_level, a line): the caller's context
// with the reference's logger (common/log.hpp: loggers::model_file). Empty: none.
using LogSink = std::function<void(int32_t level, const std::string &msg)>;

// ModelFile.is_cached: the file is there and passes the cheap checks - its size is
// size_bytes (when declared) and, when its sidecar exists, the size it records and its
// slug. Never hashes, never opens a socket.
bool is_cached(const ModelFile &f, const std::string &target);

// ModelFile.resolve: nothing when cached, else downloaded under <target>.lock (one
// process downloads, the others wait and find it cached); index: the mirror
// (InferenceSettings.model_index; "": the resolver). Throws
// depz::engines::EngineError: download_failed (nothing cached), aborted, unavailable
// (no libcurl for https), io_error.
void resolve(const ModelFile &f, const std::string &target, const DownloadProgress &progress,
             const std::string &index = "", const LogSink &log = {});

// The URL a slug is downloaded from: <index>/<slug> with a mirror (model_index), else the registry's resolver (https://depz.ai/api/public/get-model-file-link),
// its answers kept for the process. reresolve: forget the kept answer first.
std::string url_of(const std::string &slug, const std::string &index = "", bool reresolve = false);

// Tests: the resolver's URL ("" = the registry's).
void set_resolver_url_for_tests(const std::string &url);

// The waits between the tries of one download, net::Limits::unreachable_s apart; tests: shorter ones.
inline const std::vector<int> kModelRetryDelaysMs = {2000, 5000, 10000};
void set_retry_delays_for_tests(const std::vector<int> &ms);

}  // namespace depz::models
