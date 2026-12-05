// SPDX-License-Identifier: Apache-2.0
//
// The cache-dir family (contracts/sdk/cache_dir_vectors.json, made by
// tools/native/make_cache_dir_vectors.py from the reference's configure() and
// get_cache_dir()): the cache root a context resolves (src/common/cache_root.hpp,
// depz_context_cache_dir) for every platform's rules, on any host.
#include <string>

#include "common/cache_root.hpp"
#include "parity.hpp"

namespace depz::parity {

Result run_cache_dir(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "cache_dir_vectors.json");
  for (const json &v : doc.at("cases")) {
    Check c(r, v.at("platform").get<std::string>() + " " + v.at("env").dump() + " cwd " + v.at("cwd").dump() +
                   " cache_dir " + v.at("cache_dir").dump());
    depz::cache::Inputs in;
    in.platform = v.at("platform");
    const json env = v.at("env");
    in.env = [env](const char *name) -> std::optional<std::string> {
      if (!env.contains(name)) return std::nullopt;
      return env.at(name).get<std::string>();
    };
    in.cwd = v.at("cwd");
    if (!v.at("cache_dir").is_null()) in.cache_dir = v.at("cache_dir").get<std::string>();
    const auto got = depz::cache::resolve_cache_root(in);
    const json &want = v.at("root");
    if (want.is_object())
      c.truth("refused by the reference, resolved here: " + got.value_or(""), !got.has_value());
    else
      c.equal("root", got.value_or("(none)"), want.get<std::string>());
  }
  return r;
}

}  // namespace depz::parity
