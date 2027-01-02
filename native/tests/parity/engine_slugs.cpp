// SPDX-License-Identifier: Apache-2.0
//
// The engine-slugs family (contracts/model-support/engine_slugs.json, tools/native/
// make_engine_slug_vectors.py): the recorded parse_engine_slug answers against depz_engine_parse_slug
// (inference/models.cpp, open): the two parts of every slug engines.json names, in capitals and
// with a device number, and of malformed ones; a refusal's code, message and details. A slug
// null is C NULL. The size asked first (buf NULL): invalid_argument and the size needed.
#include <depz/inference.h>

#include <string>

#include "parity.hpp"

namespace depz::parity {

Result run_engine_slugs(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "model-support" / "engine_slugs.json");
  for (const json &v : doc.at("cases")) {
    const bool null_slug = v.at("slug").is_null();
    const std::string slug = null_slug ? std::string() : v.at("slug").get<std::string>();
    const char *arg = null_slug ? nullptr : slug.c_str();
    Check c(r, "depz_engine_parse_slug " + v.at("slug").dump());
    size_t needed = 0;
    const depz_status sized = depz_engine_parse_slug(arg, nullptr, 0, &needed);
    if (v.contains("expected")) {
      if (!c.equal("the size asked", std::string(depz_status_name(sized)), std::string("invalid_argument")))
        continue;
      std::string buf(needed, '\0');
      const depz_status st = depz_engine_parse_slug(arg, buf.data(), buf.size(), &needed);
      if (!c.equal("status", std::string(depz_status_name(st)), std::string("ok"))) continue;
      c.equal("parts", json::parse(buf.c_str()), v.at("expected"));
      continue;
    }
    // a refusal: the same with or without a buffer
    char buf[256];
    const depz_status st = depz_engine_parse_slug(arg, buf, sizeof buf, &needed);
    const json &want = v.at("error");
    c.equal("code (size asked)", std::string(depz_status_name(sized)), want.at("code").get<std::string>());
    if (!c.equal("code", std::string(depz_status_name(st)), want.at("code").get<std::string>())) continue;
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    c.equal("message", std::string(e.message), want.at("message").get<std::string>());
    size_t dn = 0;
    depz_last_error_details(nullptr, 0, &dn);
    std::string details(dn, '\0');
    depz_last_error_details(details.data(), details.size(), &dn);
    c.equal("details", json::parse(details.c_str()), want.at("details"));
  }
  return r;
}

}  // namespace depz::parity
