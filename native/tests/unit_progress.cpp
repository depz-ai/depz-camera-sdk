// SPDX-License-Identifier: Apache-2.0
//
// What a call tells of itself (common/progress.hpp) and what depz_progress_print writes for it
// (base/progress_print.cpp), against contracts/sdk/progress_vectors.json; the setting; the work beside a call
// (common/beside.hpp); the start times (common/start_times.cpp).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "base/progress_print.hpp"
#include "common/beside.hpp"
#include "common/progress.hpp"
#include "common/start_times.hpp"
#include "heard.hpp"

namespace fs = std::filesystem;
using depz::progress::Teller;
using depz::testing::Heard;
using nlohmann::json;

namespace {

json contract(const char *name) {
  std::ifstream in(fs::path(DEPZ_CONTRACTS_DIR) / "sdk" / name, std::ios::binary);
  REQUIRE(in);
  return json::parse(in);
}

int32_t index_of(const json &words, const std::string &word) {
  for (size_t i = 0; i < words.size(); i++)
    if (words[i].at("word") == word) return static_cast<int32_t>(i);
  FAIL("no such word: " << word);
  return -1;
}

double g_now = 0;
double test_clock() { return g_now; }

struct Kept {
  const json &rules;
  int cancel_at;
  json events = json::array();
  std::vector<std::pair<depz_progress_event_t, std::string>> raw{};

  static int32_t fn(void *user, const depz_progress_event_t *e) {
    auto &k = *static_cast<Kept *>(user);
    CHECK(e->struct_size == sizeof *e);
    k.events.push_back({{"step", k.rules["steps"][static_cast<size_t>(e->step)]["word"]},
                        {"state", k.rules["states"][static_cast<size_t>(e->state)]["word"]},
                        {"detail", k.rules["details"][static_cast<size_t>(e->detail)]["word"]},
                        {"name", e->name},
                        {"item", e->item},
                        {"items", e->items},
                        {"done", e->done},
                        {"total", e->total},
                        {"bytes_per_s", e->bytes_per_s},
                        {"seconds_left", e->seconds_left},
                        {"quiet_s", e->quiet_s},
                        {"elapsed_s", e->elapsed_s},
                        {"earlier_s", e->earlier_s},
                        {"earlier_other_model", e->earlier_other_model != 0}});
    k.raw.emplace_back(*e, e->name);
    return static_cast<int>(k.raw.size()) - 1 == k.cancel_at ? 7 : 0;
  }
};

struct Folder {
  fs::path path;
  Folder() {
    path = fs::temp_directory_path() / ("depz-progress-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(path);
  }
  ~Folder() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

}  // namespace

TEST_CASE("progress: the events and the printed text of the contract's vectors") {
  const json rules = contract("progress.json"), doc = contract("progress_vectors.json");
  for (const json &c : doc.at("cases")) {
    CAPTURE(c.at("what").get<std::string>());
    Kept kept{rules, c.at("cancel_at").is_null() ? -1 : c.at("cancel_at").get<int>()};
    Teller tell({&Kept::fn, &kept}, &test_clock);
    for (const json &w : c.at("work")) {
      const std::string op = w[0];
      if (op == "earlier") {
        tell.earlier(w[2], w[3]);
        continue;
      }
      g_now = w[1];
      const auto detail = [&](const json &word) { return index_of(rules["details"], word); };
      if (op == "begin") tell.begin(index_of(rules["steps"], w[2]), w[3], w[4], w[5], detail(w[6]));
      else if (op == "file") tell.file(w[2], w[3], w[4]);
      else if (op == "detail") tell.detail(detail(w[2]));
      else if (op == "bytes") tell.bytes(w[2], w[3]);
      else if (op == "going") tell.going();
      else if (op == "end") tell.end();
      else tell.stopped();
    }
    REQUIRE(kept.events.size() == c.at("events").size());
    for (size_t i = 0; i < kept.events.size(); i++) {
      CAPTURE(i);
      for (const auto &[field, want] : c["events"][i].items()) {
        CAPTURE(field);
        if (want.is_number()) CHECK(kept.events[i].at(field).get<double>() == doctest::Approx(want.get<double>()).epsilon(1e-6));
        else CHECK(kept.events[i].at(field) == want);
      }
    }
    for (const auto &[mode, want] : c.at("printed").items()) {
      CAPTURE(mode);
      depz::progress::Shown shown;
      std::string text;
      for (auto &[e, name] : kept.raw) {
        e.name = name.c_str();
        text += depz::progress::show(shown, index_of(rules["modes"], mode), doc.at("width"), e);
      }
      CHECK(text == want.get<std::string>());
    }
  }
}

TEST_CASE("progress: nobody listens, nothing happens") {
  Teller tell({}, [] {
    FAIL("the clock was read");
    return 0.0;
  });
  CHECK(tell.begin(DEPZ_PROGRESS_STEP_PREPARE, "x"));
  CHECK(tell.bytes(1, 2));
  CHECK(tell.going());
  tell.end();
  CHECK_FALSE(tell.in_step());
}

TEST_CASE("progress: a step whose work throws is stopped, and the thread's last error stays") {
  Heard heard;
  Teller tell({&Heard::fn, &heard});
  depz_error_set(DEPZ_E_IO_ERROR, "the work's own", nullptr);
  try {
    depz::progress::Step step(tell);
    tell.begin(DEPZ_PROGRESS_STEP_ENGINES, "x");
    throw std::runtime_error("no");
  } catch (const std::runtime_error &) {
  }
  CHECK(heard.steps == std::vector<std::string>{"engines begin", "engines stopped"});
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  CHECK(std::string(e.message) == "the work's own");
}

TEST_CASE("beside: the caller tells while the work runs on another thread; its exception comes back") {
  Heard heard;
  Teller tell({&Heard::fn, &heard});
  tell.begin(DEPZ_PROGRESS_STEP_PREPARE, "x");
  std::thread::id worker;
  depz::progress::beside(tell, depz::threads::kPrepare, [&] {
    worker = std::this_thread::get_id();
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
  });
  CHECK(worker != std::this_thread::get_id());
  CHECK(heard.calls >= 3);
  CHECK(heard.one_thread);
  CHECK_THROWS_WITH(depz::progress::beside(tell, depz::threads::kPrepare, [] { throw std::runtime_error("its own"); }),
                    "its own");
  // nobody listens: on this thread
  Teller quiet;
  depz::progress::beside(quiet, depz::threads::kPrepare, [&] { worker = std::this_thread::get_id(); });
  CHECK(worker == std::this_thread::get_id());
}

#if !defined(_WIN32)
TEST_CASE("beside: a function that throws is passed on after the work is over, which uses the caller's things") {
  bool over = false;
  Teller tell({[](void *, const depz_progress_event_t *e) -> int32_t {
                 if (e->state == DEPZ_PROGRESS_GOING) throw std::runtime_error("the program's");
                 return 0;
               },
               nullptr});
  tell.begin(DEPZ_PROGRESS_STEP_CAMERA, "x");
  CHECK_THROWS_WITH(depz::progress::beside(tell, depz::threads::kPrepare,
                                           [&] {
                                             std::this_thread::sleep_for(std::chrono::milliseconds(900));
                                             over = true;
                                           }),
                    "the program's");
  CHECK(over);
}

TEST_CASE("beside: work that is left ends alone, and a process that ends before it waits for it") {
  Folder t;
  const pid_t pid = fork();
  REQUIRE(pid >= 0);
  if (pid == 0) {
    auto b = std::make_shared<depz::progress::Beside>();
    depz::progress::Beside::start(b, depz::threads::kPrepare, [path = t.path / "done"] {
      std::this_thread::sleep_for(std::chrono::milliseconds(600));
      std::ofstream(path) << "x";
    });
    b->wait([] { return false; });
    depz::progress::Beside::leave(b);
    b.reset();
    std::exit(5);  // runs the handlers
  }
  int status = 0;
  REQUIRE(waitpid(pid, &status, 0) == pid);
  REQUIRE(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 5);
  CHECK(fs::exists(t.path / "done"));
}
#endif

TEST_CASE("start times: the same work, else another model's on the engine; short ones and damaged files") {
  Folder t;
  const std::string root = t.path.string();
  using depz::start_times::earlier;
  using depz::start_times::keep;
  const depz::start_times::Work a{"tensorrt-fp16", "fam-a", "v1", true}, b{"tensorrt-fp16", "fam-b", "v1", true};
  CHECK(earlier(root, a).seconds < 0);
  keep(root, a, 212.4);
  CHECK(earlier(root, a).seconds == doctest::Approx(212.4));
  CHECK_FALSE(earlier(root, a).other_model);
  CHECK(earlier(root, b).seconds == doctest::Approx(212.4));
  CHECK(earlier(root, b).other_model);
  auto load = a;
  load.building = false;
  keep(root, load, 2.0);  // a load of seconds is no preparation
  CHECK(earlier(root, load).seconds < 0);
  // what another program keeps in the file stays
  const fs::path file = t.path / "start-times.json";
  json d;
  {
    std::ifstream in(file);
    d = json::parse(in);
  }
  d["starts"] = {{"a-program", {{"outcome", "ready"}}}};
  std::ofstream(file) << d.dump();
  keep(root, b, 100.0);
  {
    std::ifstream in(file);
    d = json::parse(in);
  }
  CHECK(d.at("starts").at("a-program").at("outcome") == "ready");
  CHECK(d.at("prepare").size() == 2);
  std::ofstream(file) << "{\"prepare\": [1, {\"seconds\": \"x\"}, ";
  CHECK(earlier(root, a).seconds < 0);
  keep(root, a, 50.0);
  CHECK(earlier(root, a).seconds == doctest::Approx(50.0));
}

TEST_CASE("start times: writers at once lose nothing") {
  Folder t;
  const std::string root = t.path.string();
  std::vector<std::thread> writers;
  for (int w = 0; w < 4; ++w)
    writers.emplace_back([&, w] {
      for (int i = 0; i < 20; ++i)
        depz::start_times::keep(root, {"mnn", "fam-" + std::to_string(w), "v" + std::to_string(i), true}, 10.0);
    });
  for (auto &w : writers) w.join();
  std::ifstream in(t.path / "start-times.json");
  CHECK(json::parse(in).at("prepare").size() == 80);
}

TEST_CASE("the context's function: depz_progress_print where nothing would be shown costs nothing") {
  depz_config_t cfg;
  depz_config_init(&cfg);
  CHECK(cfg.progress == DEPZ_PROGRESS_MODE_AUTO);
  cfg.progress = 9;
  depz_context *ctx = nullptr;
  CHECK(depz_context_create(&cfg, &ctx) == DEPZ_E_INVALID_ARGUMENT);
  cfg.progress = DEPZ_PROGRESS_MODE_OFF;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  CHECK_FALSE(depz::progress::shows(ctx));
  CHECK(depz_context_set_progress(ctx, &depz_progress_print, ctx) == DEPZ_OK);
  CHECK(depz_context_set_progress(nullptr, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_progress_print(ctx, nullptr) == 0);
  depz_context_release(ctx);
}
