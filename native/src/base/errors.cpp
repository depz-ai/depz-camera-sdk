// SPDX-License-Identifier: Apache-2.0
//
// Status names, the version, the last error of a thread (c_api.md section 6).
#include <depz/depz.h>

#include <string>

#include "common/abi.hpp"

namespace {

struct LastError {
  depz_status code = DEPZ_OK;
  std::string message;
  std::string details = "{}";
};

LastError &last_error() noexcept {
  thread_local LastError e;
  return e;
}

// What a code means (errors.json), the message of an error set without one.
const char *status_meaning(depz_status s) noexcept {
  switch (s) {
#define DEPZ_STATUS_NAME(value, name, meaning) \
  case value:                                  \
    return meaning;
#include "base/status_names.inc"
#undef DEPZ_STATUS_NAME
    default:
      return depz_status_name(s);
  }
}

// The details of an error: a JSON object, as the reference's details are a dict.
// Anything else (no JSON, or JSON that is not an object) is kept as the text it
// was, under "details", so that nothing a caller said is lost and the details
// stay an object.
std::string details_object(const char *json) {
  if (json == nullptr || *json == '\0') return "{}";
  if (nlohmann::json::parse(json, nullptr, false).is_object()) return json;  // a failed parse is "discarded"
  return "{\"details\": " + depz::detail::json_string(json) + "}";
}

}  // namespace

extern "C" {

DEPZ_API const char *depz_status_name(depz_status s) {
  return depz::detail::guarded_or<const char *>("unknown", [&]() -> const char * {
    switch (s) {
      case DEPZ_OK:
        return "ok";
#define DEPZ_STATUS_NAME(value, name, meaning) \
  case value:                                  \
    return name;
#include "base/status_names.inc"
#undef DEPZ_STATUS_NAME
      default:
        return "unknown";
    }
  });
}

DEPZ_API const char *depz_version(void) {
  return depz::detail::guarded_or<const char *>(DEPZ_VERSION_STRING, [&]() -> const char * {
    return DEPZ_VERSION_STRING;
  });
}

DEPZ_API depz_status depz_last_error(depz_error_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    // A bad record does not replace the error it asks for.
    if (out == nullptr) return DEPZ_E_INVALID_ARGUMENT;
    if (out->struct_size < sizeof(uint32_t)) return DEPZ_E_UNSUPPORTED_VERSION;
    const LastError &e = last_error();
    depz_error_t v{};
    v.struct_size = sizeof v;
    v.code = e.code;
    depz::detail::copy_message(v.message, e.message);
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_last_error_details(char *buf, size_t cap, size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    // Reading the details must not replace them: a buffer too small says so
    // without a new last error.
    const std::string &d = last_error().details;
    if (needed) *needed = d.size() + 1;
    if (buf == nullptr || cap < d.size() + 1) return DEPZ_E_INVALID_ARGUMENT;
    d.copy(buf, d.size());
    buf[d.size()] = '\0';
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_last_error_message(char *buf, size_t cap, size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    // As the details: reading the message must not replace it.
    const std::string &m = last_error().message;
    if (needed) *needed = m.size() + 1;
    if (buf == nullptr || cap < m.size() + 1) return DEPZ_E_INVALID_ARGUMENT;
    m.copy(buf, m.size());
    buf[m.size()] = '\0';
    return DEPZ_OK;
  });
}

DEPZ_API void depz_error_set(depz_status code, const char *message, const char *details_json) {
  depz::detail::guarded_void([&] {
    LastError &e = last_error();
    try {
      e.code = code;
      // The reference's DepzError(code, message="", details=None): no message is the
      // code's meaning (errors.json), no details an empty object.
      e.message = code == DEPZ_OK ? "" : (message && *message ? message : status_meaning(code));
      e.details = code == DEPZ_OK ? "{}" : details_object(details_json);
    } catch (...) {
      e.code = code;  // out of memory: the code at least
    }
  });
}

}  // extern "C"
