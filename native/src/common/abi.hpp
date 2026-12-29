// SPDX-License-Identifier: Apache-2.0
//
// What every C function of the SDK does at the interface (contracts/sdk/c_api.md
// section 3): struct_size in and out, strings into fixed arrays, JSON into a
// caller's buffer, failures as a status with the thread's last error, no C++
// exception across, and the reference counts of the handles.
//
// Internal: never installed. The closed part (depz-camera-sdk-native-private)
// includes it; the three libraries each compile their own copy of these inline
// functions. The thread's last error lives in libdepz: every library reaches it
// through the public depz_error_set / depz_last_error.
#pragma once

#include <depz/depz.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <new>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "common/not_utf8.hpp"
#include "common/visibility.hpp"

namespace depz::detail {

// ---- failures ------------------------------------------------------------------

// A failure inside the library with the C API's status, a message and its details
// (a JSON object): the reference's DepzError(code, message, details). guarded()
// turns it into the thread's last error.
class DEPZ_EXCEPTION_VISIBLE DepzError : public std::runtime_error {
 public:
  DepzError(depz_status code, const std::string &message, std::string details = "{}")
      : std::runtime_error(message), code_(code), details_(std::move(details)) {}
  depz_status code() const noexcept { return code_; }
  const std::string &details() const noexcept { return details_; }

 private:
  depz_status code_;
  std::string details_;
};

// Sets the thread's last error and returns code: `return fail(DEPZ_E_..., "...")`.
inline depz_status fail(depz_status code, const char *message, const std::string &details = "{}") noexcept {
  depz_error_set(code, message, details.c_str());
  return code;
}

// A JSON string literal of s as Python's json.dumps writes it (ensure_ascii);
// bytes that are not UTF-8 become U+FFFD.
inline std::string json_string(std::string_view s) {
  return nlohmann::json(std::string(s)).dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
}

// A function of the C API that is part of the interface and not carried out yet.
inline depz_status not_implemented(const char *function) noexcept {
  try {
    return fail(DEPZ_E_NOT_IMPLEMENTED, "not implemented yet in the native SDK",
                "{\"function\": " + json_string(function) + "}");
  } catch (...) {
    return fail(DEPZ_E_NOT_IMPLEMENTED, "not implemented yet in the native SDK");
  }
}

// A closed entry point in a build without the closed part.
inline depz_status closed_unavailable(const char *function) noexcept {
  try {
    return fail(DEPZ_E_UNAVAILABLE, "a closed part of the SDK that this build does not have",
                "{\"function\": " + json_string(function) + ", \"part\": \"closed\"}");
  } catch (...) {
    return fail(DEPZ_E_UNAVAILABLE, "a closed part of the SDK that this build does not have");
  }
}

inline depz_status null_argument(const char *name) noexcept {
  try {
    return fail(DEPZ_E_INVALID_ARGUMENT, "a required argument is NULL",
                "{\"argument\": " + json_string(name) + "}");
  } catch (...) {
    return fail(DEPZ_E_INVALID_ARGUMENT, "a required argument is NULL");
  }
}

// The body of a C function: no exception leaves it (c_api.md section 3). Every
// function the headers export runs in one of guarded, guarded_void and guarded_or
// (tests/check_guarded.py). A text that is not UTF-8 (c_api.md: strings are UTF-8)
// stops the JSON library; that is the caller's invalid_argument.
template <class F>
depz_status guarded(F &&f) noexcept {
  try {
    return f();
  } catch (const DepzError &e) {
    return fail(e.code(), e.what(), e.details());
  } catch (const nlohmann::json::type_error &e) {
    if (e.id == 316) return fail(DEPZ_E_INVALID_ARGUMENT, "a text is not UTF-8", "{\"reason\": \"not_utf8\"}");
    return fail(DEPZ_E_INTERNAL, e.what());
  } catch (const depz::u8::NotUtf8 &e) {
    return fail(DEPZ_E_INVALID_ARGUMENT, e.what(), "{\"reason\": \"not_utf8\"}");
  } catch (const std::bad_alloc &) {
    return fail(DEPZ_E_INTERNAL, "out of memory");
  } catch (const std::exception &e) {
    return fail(DEPZ_E_INTERNAL, e.what());
  } catch (...) {
    return fail(DEPZ_E_INTERNAL, "an unknown C++ exception");
  }
}

// The body of a C function without a status (a release, depz_error_set): an
// exception ends the call, nothing else.
template <class F>
void guarded_void(F &&f) noexcept {
  try {
    f();
  } catch (...) {
  }
}

// The body of a C function that returns a value, not a status (a name, a clock,
// a retained handle): fallback when an exception ends it.
template <class T, class F>
T guarded_or(T fallback, F &&f) noexcept {
  try {
    return f();
  } catch (...) {
    return fallback;
  }
}

// A call into a program's callback (an extension). The thread's last error is
// cleared for it and put back after a success; a failure without its own
// depz_error_set gets a message naming the callback.
class CallbackScope {
 public:
  CallbackScope() {
    saved_.struct_size = sizeof saved_;
    depz_last_error(&saved_);
    size_t needed = 0;
    if (depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
      details_.assign(needed, '\0');
      depz_last_error_details(details_.data(), details_.size(), &needed);
    }
    depz_error_set(DEPZ_OK, nullptr, nullptr);
  }
  depz_status finish(depz_status s, const char *callback) noexcept {
    if (s == DEPZ_OK) {
      if (saved_.code != DEPZ_OK) depz_error_set(saved_.code, saved_.message, details_.c_str());
      return s;
    }
    // A status that is no code of errors.json: the program's mistake, invalid_argument
    // (c_api.md section 12), the status it gave in the details
    if (std::string_view(depz_status_name(s)) == "unknown") {
      try {
        return fail(DEPZ_E_INVALID_ARGUMENT, "an extension's callback returned a status that is no depz_status",
                    "{\"callback\": " + json_string(callback) + ", \"status\": " + std::to_string(s) + "}");
      } catch (...) {
        return fail(DEPZ_E_INVALID_ARGUMENT, "an extension's callback returned a status that is no depz_status");
      }
    }
    depz_error_t now{};
    now.struct_size = sizeof now;
    depz_last_error(&now);
    if (now.code != s) {
      try {
        fail(s, "an extension's callback failed", "{\"callback\": " + json_string(callback) + "}");
      } catch (...) {
        fail(s, "an extension's callback failed");
      }
    }
    return s;
  }

 private:
  depz_error_t saved_{};
  std::string details_;
};

template <class F>
depz_status call_extension(const char *callback, F &&f) noexcept {
  try {
    CallbackScope scope;
    return scope.finish(f(), callback);
  } catch (...) {
    return fail(DEPZ_E_INTERNAL, "an extension's callback failed");
  }
}

// A callback that gives a count and so has no status: one that fails sets its error
// (depz_error_set), which is the call's then, with *n 0.
template <class F>
depz_status call_count(const char *callback, size_t *n, F &&f) noexcept {
  *n = 0;
  size_t given = 0;
  const depz_status s = call_extension(callback, [&]() -> depz_status {
    given = f();
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    return e.code;
  });
  if (s == DEPZ_OK) *n = given;
  return s;
}

// ---- struct_size ---------------------------------------------------------------

// The checks of an output struct: NULL is invalid_argument, a struct_size too
// small to hold struct_size itself is unsupported_version (c_api.md section 3).
template <class T>
depz_status check_out(const T *out, const char *name = "out") noexcept {
  if (out == nullptr) return null_argument(name);
  if (out->struct_size < sizeof(uint32_t))
    return fail(DEPZ_E_UNSUPPORTED_VERSION, "the struct_size of an output struct is not set");
  return DEPZ_OK;
}

// Writes value into the caller's struct: only the bytes its struct_size covers;
// its struct_size stays the caller's.
template <class T>
void write_out(T *out, const T &value) noexcept {
  static_assert(std::is_trivially_copyable_v<T>);
  const size_t n = std::min<size_t>(out->struct_size, sizeof(T));
  if (n > sizeof(uint32_t))
    std::memcpy(reinterpret_cast<char *>(out) + sizeof(uint32_t),
                reinterpret_cast<const char *>(&value) + sizeof(uint32_t), n - sizeof(uint32_t));
}

// An input struct: the defaults of init(), then the bytes the caller's
// struct_size covers (a field beyond it keeps its default). in NULL: the defaults.
template <class T>
T read_in(const T *in, void (*init)(T *)) noexcept {
  static_assert(std::is_trivially_copyable_v<T>);
  T value;
  init(&value);
  if (in != nullptr && in->struct_size > sizeof(uint32_t)) {
    const size_t n = std::min<size_t>(in->struct_size, sizeof(T));
    std::memcpy(reinterpret_cast<char *>(&value) + sizeof(uint32_t),
                reinterpret_cast<const char *>(in) + sizeof(uint32_t), n - sizeof(uint32_t));
  }
  value.struct_size = sizeof(T);
  return value;
}

// A vtable of the program's: the fields its struct_size covers, the rest NULL.
template <class T>
T read_vtable(const T *in) noexcept {
  static_assert(std::is_trivially_copyable_v<T>);
  T value{};
  const size_t n = std::min<size_t>(in->struct_size, sizeof(T));
  std::memcpy(&value, in, n);
  value.struct_size = sizeof(T);
  return value;
}

// ---- strings -------------------------------------------------------------------

// A log line into a fixed array (an error's message, a reason): cut at a UTF-8
// character boundary when longer, NUL-terminated. The header says these fields
// may be cut; no other text is (copy_text).
template <size_t N>
void copy_message(char (&dst)[N], std::string_view src) noexcept {
  size_t n = std::min(src.size(), N - 1);
  while (n > 0 && n < src.size() && (static_cast<unsigned char>(src[n]) & 0xC0) == 0x80) n--;
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

// Into a fixed array, whole or not at all: a value that does not fit (with its
// NUL) is invalid_data naming the field, never cut (a cut serial or name would
// name another camera). dst is left empty then.
// The copy alone, for code outside the C API's error state (the capture
// library): false, dst empty, when src does not fit.
[[nodiscard]] inline bool copy_whole(char *dst, size_t cap, std::string_view src) noexcept {
  if (src.size() >= cap) {
    dst[0] = '\0';
    return false;
  }
  std::memcpy(dst, src.data(), src.size());
  dst[src.size()] = '\0';
  return true;
}
// The invalid_data of a text that does not fit its field.
inline depz_status does_not_fit(const char *field, size_t cap, size_t value_size) noexcept {
  return fail(DEPZ_E_INVALID_DATA, (std::string(field) + " does not fit its field").c_str(),
              "{\"field\": \"" + std::string(field) + "\", \"size\": " + std::to_string(cap) +
                  ", \"value_size\": " + std::to_string(value_size) + "}");
}
[[nodiscard]] inline depz_status copy_text(char *dst, size_t cap, std::string_view src, const char *field) noexcept {
  return copy_whole(dst, cap, src) ? DEPZ_OK : does_not_fit(field, cap, src.size() + 1);
}
template <size_t N>
[[nodiscard]] depz_status copy_text(char (&dst)[N], std::string_view src, const char *field) noexcept {
  return copy_text(dst, N, src, field);
}
// The same where the caller is in guarded() and returns a value: throws DepzError(invalid_data).
template <size_t N>
void copy_text_or_throw(char (&dst)[N], std::string_view src, const char *field) {
  if (!copy_whole(dst, N, src))
    throw DepzError(DEPZ_E_INVALID_DATA, std::string(field) + " does not fit its field",
                    "{\"field\": \"" + std::string(field) + "\", \"size\": " + std::to_string(N) +
                        ", \"value_size\": " + std::to_string(src.size() + 1) + "}");
}

// Into a caller's buffer (buf, cap, &needed): too small is invalid_argument
// with the size needed (with the NUL).
inline depz_status write_text(std::string_view text, char *buf, size_t cap, size_t *needed) noexcept {
  if (needed) *needed = text.size() + 1;
  if (buf == nullptr || cap < text.size() + 1) {
    return fail(DEPZ_E_INVALID_ARGUMENT, "the buffer is too small");
  }
  std::memcpy(buf, text.data(), text.size());
  buf[text.size()] = '\0';
  return DEPZ_OK;
}

inline std::string text_or(const char *s, const char *fallback) { return s ? s : fallback; }

// ---- reference counts ------------------------------------------------------------

// Every handle: one reference for its creator; the last release frees it. A
// handle holds references to what it was made from (c_api.md section 4).
struct Object {
  std::atomic<uint32_t> refs{1};
  Object() = default;
  Object(const Object &) = delete;
  Object &operator=(const Object &) = delete;
  virtual ~Object() = default;
  // The last reference is gone, on this thread: frees it (a source on its own pump: elsewhere).
  virtual void last_release() noexcept { delete this; }
};

template <class T>
T *retain(T *o) noexcept {
  if (o) static_cast<Object *>(o)->refs.fetch_add(1, std::memory_order_relaxed);
  return o;
}

inline void release(Object *o) noexcept {
  if (o && o->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) o->last_release();
}

// One counted reference, held by another object.
template <class T>
class Ref {
 public:
  Ref() = default;
  static Ref adopt(T *p) noexcept {  // takes over a reference
    Ref r;
    r.p_ = p;
    return r;
  }
  static Ref share(T *p) noexcept { return adopt(retain(p)); }
  Ref(const Ref &o) noexcept : p_(retain(o.p_)) {}
  Ref &operator=(const Ref &o) noexcept {
    if (this != &o) {
      release(p_);
      p_ = retain(o.p_);
    }
    return *this;
  }
  Ref(Ref &&o) noexcept : p_(std::exchange(o.p_, nullptr)) {}
  Ref &operator=(Ref &&o) noexcept {
    if (this != &o) {
      release(p_);
      p_ = std::exchange(o.p_, nullptr);
    }
    return *this;
  }
  ~Ref() { release(p_); }

  T *get() const noexcept { return p_; }
  T *operator->() const noexcept { return p_; }
  explicit operator bool() const noexcept { return p_ != nullptr; }
  T *give() noexcept { return std::exchange(p_, nullptr); }  // hands the reference out

 private:
  T *p_ = nullptr;
};

// Bytes per pixel of a pixel format; 0 for an unknown one.
inline int32_t bytes_per_pixel(depz_pixel_format f) noexcept {
  switch (f) {
    case DEPZ_PIX_BGR8: return 3;
    case DEPZ_PIX_F32: return 4;
    case DEPZ_PIX_XYZ_F32: return 12;
    default: return 0;
  }
}

}  // namespace depz::detail
