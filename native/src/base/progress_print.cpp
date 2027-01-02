// SPDX-License-Identifier: Apache-2.0
#include "base/progress_print.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include "common/abi.hpp"
#include "common/context.hpp"
#include "common/u8path.hpp"

namespace depz::progress {

namespace {

// Before this much of a step nothing is shown: a cached start stays silent.
constexpr double kShownFromS = 1.0;
constexpr double kPlainEveryS = 10.0, kJsonEveryS = 1.0;
// A pause of the network shorter than this is not worth a word.
constexpr double kQuietS = 5.0;

std::string text(const char *format, double v) {
  char buf[48];
  std::snprintf(buf, sizeof buf, format, v);
  for (char *c = buf; *c != '\0'; c++)
    if (*c == ',') *c = '.';  // the program's locale
  return buf;
}
std::string clock_text(double seconds) {
  const auto s = static_cast<long long>(std::max(0.0, seconds));
  char buf[48];
  std::snprintf(buf, sizeof buf, "%lld:%02lld", s / 60, s % 60);
  return buf;
}
std::string mb(double bytes) { return text(bytes / 1e6 < 10 ? "%.1f" : "%.0f", bytes / 1e6); }

std::string plain(const char *name) {
  std::string out(name != nullptr ? name : "");
  for (char &c : out)
    if (c < 0x20 || c > 0x7e) c = '?';
  return out;
}

bool starts(std::string_view s, std::string_view with) { return s.substr(0, with.size()) == with; }
bool ends(std::string_view s, std::string_view with) {
  return s.size() >= with.size() && s.substr(s.size() - with.size()) == with;
}

const char *target(std::string_view engine) {
  if (starts(engine, "tensorrt")) return "the GPU (TensorRT)";
  if (starts(engine, "rknn") || ends(engine, "npu")) return "the NPU";
  if (engine == "mnn" || ends(engine, "cpu")) return "the processor";
  return engine.empty() ? "this machine" : "the GPU";
}

// ": 12 of 40 MB, 8.1 MB/s, 0:04 left"
std::string bytes_text(const depz_progress_event_t &e) {
  const auto done = static_cast<double>(e.done), total = static_cast<double>(e.total);
  std::string out = e.done <= 0 ? "connecting" : e.total > 0 ? mb(done) + " of " + mb(total) + " MB" : mb(done) + " MB";
  if (e.quiet_s >= kQuietS)
    return (e.done > 0 ? out + ", " : "") + "no answer from the network for " + clock_text(e.quiet_s) + ", still trying";
  if (e.bytes_per_s > 0) out += ", " + mb(e.bytes_per_s) + " MB/s";
  if (e.seconds_left >= 0) out += ", " + clock_text(e.seconds_left + 0.99) + " left";
  return out;
}

std::string files_text(const depz_progress_event_t &e, const char *other) {
  switch (e.detail) {
    case DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER:
      return std::string("another program ") + other + " it, waiting: " + clock_text(e.elapsed_s);
    case DEPZ_PROGRESS_DETAIL_CHECKING:
      return e.total > 0 && e.done >= e.total ? mb(static_cast<double>(e.total)) + " MB arrived, checking the file"
                                              : std::string("checking the file");
    case DEPZ_PROGRESS_DETAIL_UNPACKING:
      return "unpacking";
    default:
      return bytes_text(e);
  }
}

std::string of_items(const depz_progress_event_t &e) {
  return e.items > 1 ? " (" + std::to_string(e.item) + " of " + std::to_string(e.items) + ")" : "";
}

const char *step_word(depz_progress_step s) {
  constexpr const char *kWords[] = {"camera", "download", "prepare", "picture", "engines"};
  return s >= 0 && s < 5 ? kWords[s] : "";
}
const char *state_word(depz_progress_state s) {
  constexpr const char *kWords[] = {"begin", "going", "end", "stopped"};
  return s >= 0 && s < 4 ? kWords[s] : "";
}
const char *detail_word(depz_progress_detail d) {
  constexpr const char *kWords[] = {"", "waiting_for_other", "checking", "unpacking", "building", "warmup", "starting_again"};
  return d >= 0 && d < 7 ? kWords[d] : "";
}

std::string number(double v) { return v < 0 ? "-1" : text("%.2f", v); }

std::string json_line(const depz_progress_event_t &e) {
  return std::string("{\"schema\": \"depz.start/1\", \"event\": \"step\", \"step\": \"") + step_word(e.step) +
         "\", \"state\": \"" + state_word(e.state) + "\", \"detail\": \"" + detail_word(e.detail) +
         "\", \"name\": " + detail::json_string(e.name != nullptr ? e.name : "") + ", \"item\": " +
         std::to_string(e.item) + ", \"items\": " + std::to_string(e.items) + ", \"done\": " + std::to_string(e.done) +
         ", \"total\": " + std::to_string(e.total) + ", \"bytes_per_s\": " +
         (e.bytes_per_s < 0 ? "-1" : text("%.0f", e.bytes_per_s)) + ", \"seconds_left\": " + number(e.seconds_left) +
         ", \"quiet_s\": " + number(e.quiet_s) + ", \"elapsed_s\": " + number(e.elapsed_s) +
         ", \"earlier_s\": " + number(e.earlier_s) + ", \"earlier_other_model\": " +
         (e.earlier_other_model != 0 ? "true" : "false") + "}\n";
}

struct Console {
  bool terminal = false, rewrites = false;
};

const Console &console() {
  static const Console c = [] {
    Console found;
#if defined(_WIN32)
    DWORD mode = 0;
    found.terminal = GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &mode) != 0;
#else
    found.terminal = ::isatty(STDERR_FILENO) == 1;
#endif
    const char *term = u8::getenv("TERM");
    found.rewrites = found.terminal && (term == nullptr || std::string_view(term) != "dumb");
    return found;
  }();
  return c;
}

int console_width() {
#if defined(_WIN32)
  CONSOLE_SCREEN_BUFFER_INFO info;
  if (GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &info))
    return info.srWindow.Right - info.srWindow.Left + 1;
#else
  winsize size{};
  if (::ioctl(STDERR_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0) return size.ws_col;
#endif
  return 80;
}

depz_progress_mode mode_of(const depz_context *ctx) {
  const depz_progress_mode asked = ctx != nullptr ? ctx->config.progress : DEPZ_PROGRESS_MODE_AUTO;
  if (asked != DEPZ_PROGRESS_MODE_AUTO) return asked;
  return !console().terminal ? DEPZ_PROGRESS_MODE_OFF
         : console().rewrites ? DEPZ_PROGRESS_MODE_AUTO
                              : DEPZ_PROGRESS_MODE_PLAIN;
}

}  // namespace

std::string words(const depz_progress_event_t &e) {
  const std::string name = plain(e.name), time = clock_text(e.elapsed_s);
  const bool end = e.state == DEPZ_PROGRESS_END;
  switch (e.step) {
    case DEPZ_PROGRESS_STEP_CAMERA:
      if (e.detail == DEPZ_PROGRESS_DETAIL_STARTING_AGAIN)
        return "starting the camera " + (name.empty() ? std::string() : name + " ") + "again (one eye sent no picture): " + time;
      return (end ? "opened " : "opening ") + (name.empty() ? std::string("the source") : "the camera " + name) +
             (end ? " in " : ": ") + time;
    case DEPZ_PROGRESS_STEP_DOWNLOAD:
      return end ? "model downloaded in " + time : "downloading the model" + of_items(e) + ": " + files_text(e, "downloads");
    case DEPZ_PROGRESS_STEP_ENGINES:
      return end ? "engine files ready in " + time
                 : "engine files" + of_items(e) + (name.empty() ? "" : ", " + name) + ": " + files_text(e, "installs");
    case DEPZ_PROGRESS_STEP_PREPARE: {
      if (end) return "model prepared in " + time;
      if (e.detail == DEPZ_PROGRESS_DETAIL_WARMUP) return std::string("first run of the model on ") + target(name) + ": " + time;
      std::string out = std::string("preparing the model for ") + target(name) + ": " + time;
      if (e.earlier_s >= 0)
        out += e.earlier_other_model != 0 ? " (another model took " + clock_text(e.earlier_s) + " here)"
                                          : " (it took " + clock_text(e.earlier_s) + " here before)";
      else if (e.detail == DEPZ_PROGRESS_DETAIL_BUILDING)
        out += " (once per model, up to 10 minutes)";
      return out;
    }
    case DEPZ_PROGRESS_STEP_PICTURE:
      return end ? "first picture after " + time : "waiting for the first picture: " + time;
    default:
      return "";
  }
}

std::string show(Shown &s, depz_progress_mode mode, int width, const depz_progress_event_t &e) {
  if (mode == DEPZ_PROGRESS_MODE_OFF) return "";
  const bool over = e.state == DEPZ_PROGRESS_END || e.state == DEPZ_PROGRESS_STOPPED;
  std::string out;
  if (e.state == DEPZ_PROGRESS_BEGIN) {
    if (s.line > 0) out = "\n";  // a cancelled call's: it had no last word
    s = {};
  }
  const bool changed = e.state == DEPZ_PROGRESS_BEGIN || e.detail != s.detail || e.item != s.item;
  s.detail = e.detail;
  s.item = e.item;
  if (mode == DEPZ_PROGRESS_MODE_JSON) {
    if (!changed && !over && e.elapsed_s - s.at_s < kJsonEveryS - 1e-9) return out;
    s.at_s = e.elapsed_s;
    return out + json_line(e);
  }
  if (!s.said && (over || e.elapsed_s < kShownFromS)) return out;
  if (mode == DEPZ_PROGRESS_MODE_PLAIN) {
    if (e.state == DEPZ_PROGRESS_STOPPED) return out;  // the call says why
    if (s.said && !changed && !over && e.elapsed_s - s.at_s < kPlainEveryS - 1e-9) return out;
    s.said = true;
    s.at_s = e.elapsed_s;
    return out + "depz: " + words(e) + "\n";
  }
  s.said = true;
  if (e.state == DEPZ_PROGRESS_STOPPED) {
    s.line = 0;
    return out + "\n";
  }
  std::string line = "depz: " + words(e);
  if (const size_t fits = width > 1 ? static_cast<size_t>(width - 1) : 1; line.size() > fits) line.resize(fits);
  const size_t before = std::exchange(s.line, over ? 0 : line.size());
  out += "\r" + line;
  if (line.size() < before) out.append(before - line.size(), ' ');
  if (over) out += "\n";
  return out;
}

bool shows(const depz_context *ctx) { return mode_of(ctx) != DEPZ_PROGRESS_MODE_OFF; }

}  // namespace depz::progress

extern "C" DEPZ_API int32_t depz_progress_print(void *user, const depz_progress_event_t *event) {
  depz::detail::guarded_void([&] {
    const auto *const ctx = static_cast<const depz_context *>(user);
    if (ctx != nullptr && event != nullptr) ctx->printed++;
    const depz_progress_mode mode = depz::progress::mode_of(ctx);
    if (mode == DEPZ_PROGRESS_MODE_OFF) return;
    // the events of a call come on its thread
    static thread_local depz::progress::Shown shown;
    if (event == nullptr) {
      if (std::exchange(shown.line, 0) > 0) {
        std::fputs("\n", stderr);
        std::fflush(stderr);
      }
      return;
    }
    const std::string out = depz::progress::show(
        shown, mode, mode == DEPZ_PROGRESS_MODE_AUTO ? depz::progress::console_width() : 0, *event);
    if (out.empty()) return;
    std::fwrite(out.data(), 1, out.size(), stderr);
    std::fflush(stderr);
  });
  return 0;
}
