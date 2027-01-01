// SPDX-License-Identifier: Apache-2.0
//
// depz-camera: the SDK's command for people and for scripts, on the public C API.
//
//   depz-camera prepare   does now what a first start would do: the engine, the model, its preparation
//   depz-camera check     what is installed here, what is missing and the command that repairs it
//
// The results go to standard output (--json: one document), progress and errors to standard error. Exit
// codes: the installer's (kExit...).
#include <depz/inference.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

using nlohmann::json;

// installer/bootstrap_core.py EXIT_CODES
constexpr int kExitOk = 0, kExitFailed = 1, kExitUsage = 2, kExitUnsupported = 3, kExitNetwork = 4, kExitProblems = 5,
              kExitDisk = 9, kExitCancelled = 130;

constexpr const char *kUsage =
    "depz-camera " DEPZ_VERSION_STRING
    " - prepares and checks this computer for DEPZ cameras\n"
    "\n"
    "  depz-camera check      What is installed, what is missing, and the command that repairs it.\n"
    "                         Changes nothing.\n"
    "  depz-camera prepare    Installs what this computer needs to compute depth, and prepares it, so\n"
    "                         that the first start is quick and needs no internet. It chooses what\n"
    "                         suits this computer: most people need nothing more.\n"
    "\n"
    "For those who want something else:\n"
    "\n"
    "prepare [MODEL [VARIANT [ENGINE]]]   another model than the recommended one (\"default\")\n"
    "  --engine ENGINE            what runs the model, for example onnx-cpu or tensorrt-fp16\n"
    "  --size WIDTHxHEIGHT        the size of the picture the model works on\n"
    "  --all-for-this-machine     for every engine that works here, not only the best one\n"
    "  --accept-license ID,...    accept the named licences of engine parts by other companies\n"
    "  --json                     the result as JSON on standard output\n"
    "check\n"
    "  --expect-engine ENGINE     fail when this engine is not available\n"
    "  --no-camera-scan           list the cameras without asking what they are\n"
    "  --json                     the report as JSON (depz.check/1)\n"
    "\n"
    "Exit codes: 0 done, 1 failed, 2 wrong command, 3 not possible on this computer,\n"
    "4 download failed (run it again: it goes on), 5 check found a problem, 9 disk full, 130 cancelled.\n";

// How the person started it: a package's launcher that is on no PATH says so (npx @depz/camera-sdk), and every
// command this program names is then one that can be typed.
std::string spelled(std::string text) {
  const char *name = std::getenv("DEPZ_CAMERA_COMMAND");
  if (name == nullptr || *name == '\0') return text;
  for (const char *word : {"depz-camera check", "depz-camera prepare", "depz-camera --help"}) {
    const std::string to = name + std::string(word + std::string("depz-camera").size());
    for (size_t at = 0; (at = text.find(word, at)) != std::string::npos; at += to.size())
      text.replace(at, std::string(word).size(), to);
  }
  return text;
}

std::atomic<int> interrupted{0};
std::atomic<bool> nothing_to_keep{false};  // `check`: it ends where it is
void on_interrupt(int) {
  if (interrupted.exchange(1) != 0 || nothing_to_keep.load()) std::_Exit(kExitCancelled);  // the second time: now
  std::signal(SIGINT, on_interrupt);  // Windows takes the handler away
}

int32_t on_progress(void *ctx, const depz_progress_event_t *event) {
  depz_progress_print(ctx, event);
  return interrupted.load();
}

bool stderr_is_terminal() {
#if defined(_WIN32)
  return _isatty(_fileno(stderr)) != 0;
#else
  return isatty(2) != 0;
#endif
}

struct Error {
  depz_status code = DEPZ_OK;
  std::string message;
  json details;
};

Error last_error() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  Error out{e.code, e.message, json::object()};
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string text(needed, '\0');
  if (needed > 0 && depz_last_error_details(text.data(), text.size(), &needed) == DEPZ_OK) {
    json d = json::parse(text.c_str(), nullptr, false);
    if (d.is_object()) out.details = std::move(d);
  }
  return out;
}

struct Args {
  std::string command, model, variant, engine, licences, expect;
  int32_t in_w = 0, in_h = 0;
  bool json = false, all = false, scan = true;
};

int wrong(const std::string &what) {
  std::fprintf(stderr, "depz-camera: %s\n%s\n", what.c_str(), spelled("See: depz-camera --help").c_str());
  return kExitUsage;
}

const char *text_or_null(const std::string &s) { return s.empty() ? nullptr : s.c_str(); }

// The command as a person types it, with what the last one lacked.
std::string command_of(const Args &a, const std::string &licence) {
  std::string c = "depz-camera prepare";
  if (!a.model.empty()) c += " " + a.model;
  if (!a.variant.empty()) c += " " + a.variant;
  if (!a.engine.empty()) c += " --engine " + a.engine;
  if (a.in_w > 0) c += " --size " + std::to_string(a.in_w) + "x" + std::to_string(a.in_h);
  if (a.all) c += " --all-for-this-machine";
  if (a.json) c += " --json";
  return c + " --accept-license " + (a.licences.empty() ? "" : a.licences + ",") + licence;
}

int exit_of(const Error &e) {
  if (e.details.value("disk_full", false)) return kExitDisk;
  switch (e.code) {
    case DEPZ_OK: return kExitOk;
    case DEPZ_E_ABORTED: return kExitCancelled;
    case DEPZ_E_INVALID_ARGUMENT: return kExitUsage;
    case DEPZ_E_NOT_FOUND:  // an unknown name; or a file of the package itself is gone
      return e.details.contains("component") ? kExitFailed : kExitUsage;
    case DEPZ_E_UNSUPPORTED_PLATFORM:
    case DEPZ_E_MODEL_NOT_OFFERED: return kExitUnsupported;
    case DEPZ_E_DOWNLOAD_FAILED: return kExitNetwork;
    case DEPZ_E_UNAVAILABLE:  // no such hardware here: nothing to install helps
      return e.details.contains("device_missing") ? kExitUnsupported : kExitFailed;
    default: return kExitFailed;
  }
}

bool wants_licence(const Error &e) { return e.details.contains("licence") && e.details["licence"].is_string(); }

void say_error(const Args &a, const Error &e, int code) {
  if (code == kExitCancelled) {
    std::fputs("Cancelled. What was downloaded is kept: the same command goes on from there.\n", stderr);
  } else if (wants_licence(e)) {
    std::fprintf(stderr,
                 "Not done: a part of this engine is by another company, and its licence must be accepted first.\n"
                 "  Read it:           %s\n"
                 "  If you accept it:  %s\n",
                 e.details.value("url", std::string()).c_str(), spelled(command_of(a, e.details["licence"])).c_str());
  } else {
    std::fprintf(stderr, "Failed: %s\n", e.message.c_str());
    if (code == kExitDisk) std::fputs("  The disk is full: free some space, then run the same command.\n", stderr);
    else if (code == kExitNetwork) std::fputs("  Run the same command again. If it fails again, check the internet connection, or try later.\n", stderr);
    else if ((code == kExitUnsupported || e.code == DEPZ_E_UNAVAILABLE) && !a.engine.empty())
      std::fputs(spelled("  Without a name it takes what suits this computer: depz-camera prepare\n").c_str(), stderr);
    else if (code != kExitUsage) std::fputs(spelled("  What is missing here: depz-camera check\n").c_str(), stderr);
  }
}

// A failure before there is a result: the JSON of a program that asked for it says so too.
int failed_before(const Args &a, const char *schema, const Error &e, int code) {
  std::fprintf(stderr, "Failed: %s\n", e.message.c_str());
  if (!a.json) return code;
  json out = {{"schema", schema}, {"ok", false},
              {"error", {{"code", depz_status_name(e.code)}, {"message", e.message}, {"details", e.details}}}};
  if (a.command == "prepare") out["exit_code"] = code, out["prepared"] = json::array();
  else out["checks"] = json::array();
  std::printf("%s\n", out.dump(2, ' ', false, json::error_handler_t::replace).c_str());
  return code;
}

// ---- prepare ---------------------------------------------------------------------------

struct Prepared {
  json done = json::array();
  json error;  // of the first that failed
  int exit = kExitOk;
};

bool prepare_one(depz_context *ctx, const Args &a, const std::string &engine, Prepared &all, std::string *ran = nullptr) {
  depz_prepare_options_t o;
  depz_prepare_options_init(&o);
  o.model = text_or_null(a.model);
  o.variant = text_or_null(a.variant);
  o.engine = text_or_null(engine);
  o.in_w = a.in_w;
  o.in_h = a.in_h;
  o.accept_licenses = text_or_null(a.licences);
  depz_prepared_t p{};
  p.struct_size = sizeof p;
  if (depz_prepare_model(ctx, &o, on_progress, ctx, &p) != DEPZ_OK) {
    const Error e = last_error();
    // one engine of several does not run this model: no failure
    if (a.all && ran == nullptr && e.code == DEPZ_E_MODEL_NOT_OFFERED) return true;
    const int code = exit_of(e);
    depz_progress_print(ctx, nullptr);  // the line of a cancelled step is ended before another word
    if (!a.json && !engine.empty() && a.all) std::fprintf(stderr, "%s: ", engine.c_str());
    if (!a.json) say_error(a, e, code);
    if (all.exit == kExitOk) {
      all.exit = code;
      all.error = {{"code", depz_status_name(e.code)}, {"message", e.message}, {"details", e.details}};
      if (wants_licence(e)) all.error["fix"] = command_of(a, e.details["licence"]);
    }
    return false;
  }
  if (ran != nullptr) *ran = p.engine;
  json one = {{"model", p.model}, {"variant", p.variant}, {"engine", p.engine}, {"width", p.in_w}, {"height", p.in_h},
              {"installed_pack", p.installed_pack}, {"licence", p.licence}, {"licence_url", p.licence_url}};
  if (!a.json) {
    const std::string on = p.engine[0] != '\0' ? std::string(" on ") + p.engine : std::string();
    std::printf("Ready: %s %s%s\n", p.model, p.variant, on.c_str());
    if (p.licence[0] != '\0') std::printf("The model's licence: %s, %s\n", p.licence, p.licence_url);
    std::fflush(stdout);
  }
  all.done.push_back(std::move(one));
  return true;
}

int prepare(depz_context *ctx, const Args &a) {
  Prepared all;
  std::string first;
  bool go = prepare_one(ctx, a, a.engine, all, &first);  // it brings an engine where there is none
  if (go && a.all) {
    std::vector<std::string> engines;
    depz_engine_list *list = nullptr;
    size_t n = 0;
    if (depz_describe_engines(ctx, &list) == DEPZ_OK) depz_engine_list_count(list, &n);
    for (size_t i = 0; i < n; i++) {
      depz_engine_info_t e{};
      e.struct_size = sizeof e;
      if (depz_engine_list_at(list, i, &e) == DEPZ_OK && e.available && !e.explicit_only && !e.hidden && first != e.slug)
        engines.push_back(e.slug);
    }
    depz_engine_list_release(list);
    for (const std::string &e : engines) {
      if (first.empty() || interrupted.load() != 0) break;  // "": a classical matcher
      prepare_one(ctx, a, e, all);
    }
    if (interrupted.load() != 0) all.exit = kExitCancelled;
  }
  if (a.json) {
    json out = {{"schema", "depz.prepare/1"}, {"ok", all.exit == kExitOk}, {"exit_code", all.exit}, {"prepared", all.done}};
    if (!all.error.is_null()) out["error"] = all.error;
    std::printf("%s\n", out.dump(2, ' ', false, json::error_handler_t::replace).c_str());
  } else if (all.exit == kExitOk) {
    std::puts("The next start with it needs no internet and no preparation.");
  }
  return all.exit;
}

// ---- check -----------------------------------------------------------------------------

const char *label(const std::string &id) {
  static const struct {
    const char *id, *label;
  } kLabels[] = {{"host", "Computer"},
                 {"engines", "Depth software"},
                 {"engine_expected", "Depth software"},
                 {"gpu_engine", "Graphics card"},
                 {"npu_runtime", "NPU library"},
                 {"npu_driver", "NPU driver"},
                 {"stand_in_camera", "Test setting"},
                 {"cameras", "Cameras"},
                 {"camera_identity", "Camera"},
                 {"camera_not_listed", "Camera"},
                 {"camera_access", "Camera"},
                 {"camera_rule", "Camera permission"},
                 {"camera_scan", "Camera"},
                 {"model_cache", "Downloaded models"},
                 {"disk", "Disk"}};
  for (const auto &l : kLabels)
    if (id == l.id) return l.label;
  return id.c_str();
}

// What a person reads in place of the report's message (a program gets that), where it is about what the
// reader does not know: engines, groups, a cache.
std::string words_of(const depz_check_item_t &c) {
  const std::string id = c.id, code = c.code;
  if (id == "engines" && code == "none") return "not installed yet: nothing here can compute depth from the camera's pictures";
  if (id == "engines" && code == "package_damaged") return "a file of this SDK is missing, so nothing here can compute depth";
  if (id == "engines" && c.status == DEPZ_CHECK_OK) return std::string("installed (") + c.message + ")";
  if (id == "cameras" && code == "none") return "no DEPZ camera found: plug it in";
  if (id == "camera_rule" && code == "not_in_group")
    return "Linux may refuse to open the camera for this user. Only needed when the camera does not open:";
  if (id == "model_cache" && code == "empty")
    return "none yet; a model downloads by itself when it is first used, or now: depz-camera prepare";
  return c.message;
}

// A fix is a command or a sentence; what follows a command after ", then" goes on a line of its own, so
// that the line with -> can be copied whole.
void print_fix(const std::string &fix) {
  const size_t then = fix.find(", then ");
  std::printf("          -> %s\n", spelled(fix.substr(0, then)).c_str());
  if (then != std::string::npos) std::printf("             %s\n", fix.substr(then + 2).c_str());
}

int check(depz_context *ctx, const Args &a) {
  depz_check_options_t o;
  depz_check_options_init(&o);
  o.expect_engine = text_or_null(a.expect);
  if (!a.scan) o.camera_scan = DEPZ_SWITCH_OFF;
  depz_check_report *report = nullptr;
  if (depz_check(ctx, &o, &report) != DEPZ_OK) {
    const Error e = last_error();
    return failed_before(a, "depz.check/1", e, exit_of(e));
  }
  size_t n = 0;
  depz_check_report_count(report, &n);
  int failed = 0, warned = 0;
  bool camera_waits = false;  // one is attached that does not start as it is
  if (!a.json) std::printf("DEPZ camera SDK %s\n\n", depz_version());
  for (size_t i = 0; i < n; i++) {
    depz_check_item_t c{};
    c.struct_size = sizeof c;
    if (depz_check_report_at(report, i, &c) != DEPZ_OK) continue;
    failed += c.status == DEPZ_CHECK_FAIL;
    warned += c.status == DEPZ_CHECK_WARN;
    camera_waits = camera_waits || (c.status == DEPZ_CHECK_WARN && std::string(c.id) == "camera_scan");
    if (a.json) continue;
    const char *mark = c.status == DEPZ_CHECK_OK     ? "[ok]     "
                       : c.status == DEPZ_CHECK_INFO ? "         "
                       : c.status == DEPZ_CHECK_WARN ? "[warning]"
                                                     : "[problem]";
    std::printf("%s %s: %s\n", mark, label(c.id), spelled(words_of(c)).c_str());
    if (c.fix[0] != '\0') print_fix(c.fix);
  }
  if (a.json) {
    size_t needed = 0;
    depz_check_report_json(report, nullptr, 0, &needed);
    std::string text(needed, '\0');
    if (depz_check_report_json(report, text.data(), text.size(), &needed) == DEPZ_OK)
      std::printf("%s\n", json::parse(text.c_str()).dump(2).c_str());
  } else if (failed + warned == 0) {
    std::puts("\nEverything is in order.");
  } else if (failed == 0 && camera_waits) {
    std::puts("\nThis computer is ready, a camera is not yet: do what the line with -> under it says.");
  } else if (failed == 0) {
    std::puts("\nIt works. What could be better is marked [warning]; the line with -> says what to do.");
  } else {
    std::printf("\n%d %s to solve: do what the line with -> under [problem] says, then run: %s\n"
                "You are done when no line says [problem].\n",
                failed, failed == 1 ? "problem" : "problems", spelled("depz-camera check").c_str());
  }
  depz_check_report_release(report);
  return failed != 0 ? kExitProblems : kExitOk;
}

// ---- the command line --------------------------------------------------------------------

bool read_size(const std::string &s, Args &a) {
  int w = 0, h = 0, end = 0;
  if (std::sscanf(s.c_str(), "%5dx%5d%n", &w, &h, &end) != 2 || static_cast<size_t>(end) != s.size() || w <= 0 || h <= 0)
    return false;
  a.in_w = w;
  a.in_h = h;
  return true;
}

int run(const std::vector<std::string> &args) {
  Args a;
  std::vector<std::string> words;
  for (size_t i = 0; i < args.size(); i++) {
    std::string name = args[i], value;
    if (name == "--help" || name == "-h" || name == "help") {
      std::fputs(spelled(kUsage).c_str(), stdout);
      return kExitOk;
    }
    if (name == "--version" || (name == "version" && words.empty())) {
      std::printf("depz-camera %s\n", depz_version());
      return kExitOk;
    }
    if (name.rfind("--", 0) != 0) {
      words.push_back(name);
      continue;
    }
    const size_t eq = name.find('=');
    const bool given = eq != std::string::npos;
    if (given) value = name.substr(eq + 1), name.resize(eq);
    const bool preparing = !words.empty() && words[0] == "prepare", checking = !words.empty() && words[0] == "check";
    if (!given && name == "--json") { a.json = true; continue; }
    if (!given && preparing && name == "--all-for-this-machine") { a.all = true; continue; }
    if (!given && checking && name == "--no-camera-scan") { a.scan = false; continue; }
    const bool takes = (preparing && (name == "--engine" || name == "--size" || name == "--accept-license")) ||
                       (checking && name == "--expect-engine");
    if (!takes) return wrong("unknown option " + args[i]);
    if (!given) {
      if (i + 1 >= args.size()) return wrong(name + " needs a value");
      value = args[++i];
    }
    if (value.empty()) return wrong(name + " needs a value");
    if (name == "--engine") a.engine = value;
    else if (name == "--accept-license") a.licences += (a.licences.empty() ? "" : ",") + value;
    else if (name == "--expect-engine") a.expect = value;
    else if (!read_size(value, a)) return wrong("--size is WIDTHxHEIGHT, for example 640x384");
  }
  if (words.empty()) {
    std::fputs(spelled(kUsage).c_str(), stderr);
    return kExitUsage;
  }
  a.command = words[0];
  if (a.command != "prepare" && a.command != "check") return wrong("unknown command " + a.command);
  if (words.size() > (a.command == "check" ? 1u : 4u)) return wrong("too many words: " + words.back());
  if (words.size() > 1 && words[1] != "default") a.model = words[1];
  if (words.size() > 2) a.variant = words[2];
  if (words.size() > 3) {
    if (!a.engine.empty() && a.engine != words[3]) return wrong("two engines: " + words[3] + " and " + a.engine);
    a.engine = words[3];
  }
  if (a.all && !a.engine.empty()) return wrong("--all-for-this-machine and an engine: name one of the two");

  const char *schema = a.command == "check" ? "depz.check/1" : "depz.prepare/1";
  depz_config_t cfg;
  depz_config_init(&cfg);
  if (depz_config_from_env(&cfg) != DEPZ_OK) {
    return failed_before(a, schema, last_error(), kExitUsage);
  }
  // a person asked for it: a log (docker build) gets lines, a program JSON
  if (cfg.progress == DEPZ_PROGRESS_MODE_AUTO && a.json) cfg.progress = DEPZ_PROGRESS_MODE_JSON;
  else if (cfg.progress == DEPZ_PROGRESS_MODE_AUTO && !stderr_is_terminal()) cfg.progress = DEPZ_PROGRESS_MODE_PLAIN;
  depz_context *ctx = nullptr;
  depz_inference_config_t models;
  depz_inference_config_init(&models);
  if (depz_context_create(&cfg, &ctx) != DEPZ_OK || depz_inference_config_from_env(&models) != DEPZ_OK ||
      depz_inference_configure(ctx, &models) != DEPZ_OK) {
    return failed_before(a, schema, last_error(), kExitFailed);
  }
  nothing_to_keep = a.command == "check";
  std::signal(SIGINT, on_interrupt);
  const int code = a.command == "prepare" ? prepare(ctx, a) : check(ctx, a);
  // the context is not released: a camera that never answered the check may still hold it
  return code;
}

// No exit handlers: a thread of a camera that does not answer may still run.
[[noreturn]] void leave(int code) {
  std::fflush(stdout);
  std::fflush(stderr);
  std::_Exit(code);
}

}  // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t **argv) {  // main's argv is in the system's code page
  SetConsoleOutputCP(CP_UTF8);
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, nullptr, 0, nullptr, nullptr);
    std::string a(n > 0 ? static_cast<size_t>(n) : 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, a.data(), n, nullptr, nullptr);
    a.pop_back();  // the NUL
    args.push_back(std::move(a));
  }
  leave(run(args));
}
#else
int main(int argc, char **argv) { leave(run(std::vector<std::string>(argv + 1, argv + argc))); }
#endif
