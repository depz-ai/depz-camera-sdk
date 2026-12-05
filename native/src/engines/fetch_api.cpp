// SPDX-License-Identifier: Apache-2.0
//
// The fetcher's C functions (depz_engines_*): the same as `depz engines ...`.
#include <depz/inference.h>

#include "common/abi.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"

using depz::engines::EngineError;
using depz::engines::engines_guarded;
using depz::engines::Fetcher;
using depz::engines::FetcherConfig;

namespace {

FetcherConfig config_of(const depz_engines_options_t *in, depz_progress_fn progress, void *user) {
  const depz_engines_options_t o = depz::detail::read_in(in, depz_engines_options_init);
  FetcherConfig c;
  if (o.engines_dir) c.engines_dir = o.engines_dir;
  if (o.index_mirror) c.index_mirror = o.index_mirror;
  if (o.platform) c.platform = o.platform;
  if (o.accept_licenses) c.accepted_licences = depz::engines::split_list(o.accept_licenses);
  if (o.ref_id) c.ref_id = o.ref_id;
  if (progress)
    c.progress = [progress, user](const char *stage, uint64_t done, uint64_t total) {
      return progress(user, stage, static_cast<int64_t>(done), total ? static_cast<int64_t>(total) : -1) == 0;
    };
  return c;
}

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_engines_list(const depz_engines_options_t *o, char *json, size_t cap,
                                                 size_t *needed) {
  return engines_guarded([&]() -> depz_status {
    Fetcher f(config_of(o, nullptr, nullptr));
    return depz::detail::write_text(f.list().dump(), json, cap, needed);
  });
}

DEPZ_INFERENCE_API depz_status depz_engines_install(const depz_engines_options_t *o, const char *packs,
                                                    depz_progress_fn progress, void *user) {
  return engines_guarded([&]() -> depz_status {
    if (packs == nullptr) return depz::detail::null_argument("packs");
    Fetcher f(config_of(o, progress, user));
    f.install(depz::engines::split_list(packs));
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engines_install_from(const depz_engines_options_t *o, const char *archive,
                                                         depz_progress_fn progress, void *user) {
  return engines_guarded([&]() -> depz_status {
    if (archive == nullptr) return depz::detail::null_argument("archive");
    Fetcher f(config_of(o, progress, user));
    f.install_from(archive);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engines_pack(const depz_engines_options_t *o, const char *packs,
                                                 const char *archive_path, depz_progress_fn progress, void *user) {
  return engines_guarded([&]() -> depz_status {
    if (packs == nullptr) return depz::detail::null_argument("packs");
    if (archive_path == nullptr) return depz::detail::null_argument("archive_path");
    Fetcher f(config_of(o, progress, user));
    f.pack(depz::engines::split_list(packs), archive_path);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engines_verify(const depz_engines_options_t *o, size_t *checked) {
  return engines_guarded([&]() -> depz_status {
    Fetcher f(config_of(o, nullptr, nullptr));
    const size_t n = f.verify();
    if (checked) *checked = n;
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engines_prune(const depz_engines_options_t *o, size_t *removed) {
  return engines_guarded([&]() -> depz_status {
    Fetcher f(config_of(o, nullptr, nullptr));
    const size_t n = f.prune();
    if (removed) *removed = n;
    return DEPZ_OK;
  });
}

}  // extern "C"
