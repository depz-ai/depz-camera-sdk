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

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "common/progress.hpp"

namespace depz::models {

struct ModelFile {
  std::string slug;      // the model registry's id
  std::string filename;  // the file in its cache folder (the extracted member's name for a ZIP)
  std::optional<std::string> sha256;
  std::optional<uint64_t> size_bytes;
  std::optional<std::string> archive_member;  // the download is a ZIP: this member is the file
  std::optional<std::string> archive_sha256;  // the ZIP itself, checked before anything is extracted
};

// Where the records of a download go (a depz_log_level, a line): the caller's context
// with the reference's logger (common/log.hpp: loggers::model_file). Empty: none.
using LogSink = std::function<void(int32_t level, const std::string &msg)>;

// ModelFile.is_cached: the file is there and passes the cheap checks - its size is
// size_bytes (when declared) and, when its sidecar exists, the size it records and its
// slug. Never hashes, never opens a socket.
bool is_cached(const ModelFile &f, const std::string &target);

// ModelFile.resolve: nothing when cached, else downloaded under <target>.lock (one
// process downloads, the others wait and find it cached); index: the mirror
// (InferenceSettings.model_index; "": the resolver). tell: the call's teller, its step begun for this
// file; it hears of the wait, the bytes, the checking and the unpacking and may cancel. Throws
// depz::engines::EngineError: download_failed (nothing cached), aborted, unavailable
// (no libcurl for https), io_error.
//
// What came of a payload stays, where a SHA-256 decides over it (its own, else that of the file in the ZIP), in
// <target>.<key>.part (key: of its slug and that hash,
// so another version's bytes are never gone on from) when the download is cancelled, cut or killed, and the
// next call goes on from it: it is hashed again first, that hash decides, and a file that was
// gone on from and is wrong is fetched once more from its first byte. Only a file whose bytes are on the
// disk (fsync) and right gets the model's name. A disk that is full keeps nothing.
void resolve(const ModelFile &f, const std::string &target, progress::Teller &tell, const std::string &index = "",
             const LogSink &log = {});

// Deletes the .part files under a folder of models that nobody has written to for kPartKeptFor (one a
// download holds the lock of stays).
inline constexpr std::chrono::hours kPartKeptFor{7 * 24};
void remove_old_parts(const std::string &models_root);

// The URL a slug is downloaded from: <index>/<slug> with a mirror (model_index), else the registry's resolver (https://depz.ai/api/public/get-model-file-link),
// its answers kept for the process. reresolve: forget the kept answer first.
// tell (may be NULL) is asked while the resolver is waited for.
std::string url_of(const std::string &slug, const std::string &index = "", bool reresolve = false,
                   progress::Teller *tell = nullptr);

// Tests: the resolver's URL ("" = the registry's).
void set_resolver_url_for_tests(const std::string &url);

// The waits between the tries of one download, net::Limits::unreachable_s apart; tests: shorter ones.
inline const std::vector<int> kModelRetryDelaysMs = {2000, 5000, 10000};
void set_retry_delays_for_tests(const std::vector<int> &ms);

}  // namespace depz::models
