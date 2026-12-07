// SPDX-License-Identifier: Apache-2.0
//
// Stages: a program's own (depz_stage_create) and the SDK's (the depth stage of
// libdepz_depth is made through the same call). Python: Stage.
#include <depz/depz.h>

#include <memory>
#include <string>

#include "base/objects.hpp"
#include "common/abi.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

// A program's frame in flight (its vtable's run): waited for and completed on the pipeline's
// worker; ended once, by complete or (dropped, failed wait) cancel. It holds its stage, so
// the stage's user outlives it.
class ProgramPending final : public depz::base::StagePending {
 public:
  ProgramPending(depz_stage *st, void *run) : st_(depz::detail::Ref<depz_stage>::share(st)), run_(run) {}
  ~ProgramPending() override {
    if (!ended_) cancel();
  }
  bool done() override { return wait(0); }
  bool wait(int64_t timeout_ms) override {
    if (ended_ || failed_.code != DEPZ_OK) return true;
    const depz_stage_vtable_t &vt = st_.get()->vt;
    const int32_t ms = static_cast<int32_t>(timeout_ms < 0 ? 0 : (timeout_ms > 60'000 ? 60'000 : timeout_ms));
    const depz_status s = depz::detail::call_extension("stage.wait", [&] { return vt.wait(vt.user, run_, ms); });
    if (s == DEPZ_OK) return true;
    if (s == DEPZ_E_TIMEOUT) return false;
    failed_ = StoredError::of_thread(s);  // the work failed: cancel ends the run, finish gives the failure
    cancel();
    return true;
  }
  depz_status finish(depz_frame *f) override {
    if (failed_.code != DEPZ_OK) return failed_.raise();
    if (ended_) return depz::detail::fail(DEPZ_E_INTERNAL, "a stage's run finished twice");
    const depz_stage_vtable_t &vt = st_.get()->vt;
    ended_ = true;  // complete ends the run whatever it gives
    return vt.complete(vt.user, run_, f);
  }
  // The pipeline stops (also a dropped frame, a failed wait): the run ended by the stage's cancel.
  void cancel() override {
    if (ended_) return;
    ended_ = true;
    const depz_stage_vtable_t &vt = st_.get()->vt;
    vt.cancel(vt.user, run_);
  }
  depz::detail::Ref<depz_stage> st_;
  void *run_;
  bool ended_ = false;
  StoredError failed_;
};

// A program's asynchronous stage (depz_stage::own_async): its submit, as the SDK's own.
class ProgramAsyncStage final : public depz::base::AsyncStage {
 public:
  explicit ProgramAsyncStage(depz_stage *st) : st_(st) {}
  depz_status submit(depz_frame *f, std::unique_ptr<depz::base::StagePending> *out) override {
    void *run = nullptr;
    const depz_status s = st_->vt.submit(st_->vt.user, f, &run);
    if (s != DEPZ_OK || run == nullptr) return s;  // a failure starts no run; NULL: done now
    *out = std::make_unique<ProgramPending>(st_, run);
    return DEPZ_OK;
  }
  int32_t parallel_runs() const override { return st_->vt.parallel_runs > 0 ? st_->vt.parallel_runs : 1; }

 private:
  depz_stage *st_;  // its owner
};

}  // namespace

depz_stage::~depz_stage() {
  own_async.reset();
  if (vt.release) vt.release(vt.user);
}

extern "C" {

DEPZ_API depz_status depz_stage_create(const depz_stage_vtable_t *vt, depz_stage **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (vt == nullptr) return depz::detail::null_argument("vt");
    if (vt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "vt->struct_size is not set");
    depz_stage_vtable_t v = depz::detail::read_vtable(vt);
    if (v.name == nullptr || *v.name == '\0') return fail(DEPZ_E_INVALID_ARGUMENT, "a stage needs a name");
    if (v.process == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "a stage needs process");
    if (v.parallel_runs < 0)
      return fail(DEPZ_E_INVALID_ARGUMENT, "a stage's parallel_runs is >= 0 (0: 1)",
                  "{\"parallel_runs\": " + std::to_string(v.parallel_runs) + "}");
    {  // the asynchronous four: all, or none
      std::string missing;
      int set = 0;
      const auto note = [&](bool has, const char *name) {
        set += has ? 1 : 0;
        if (!has) missing += std::string(missing.empty() ? "" : ", ") + "\"" + name + "\"";
      };
      note(v.submit != nullptr, "submit");
      note(v.wait != nullptr, "wait");
      note(v.complete != nullptr, "complete");
      note(v.cancel != nullptr, "cancel");
      if (set != 0 && set != 4)
        return fail(DEPZ_E_INVALID_ARGUMENT, "a stage's asynchronous frames need submit, wait, complete and cancel",
                    "{\"vtable\": \"submit,wait,complete,cancel\", \"missing\": [" + missing + "]}");
    }
    auto *st = new depz_stage();
    st->name = v.name;
    v.name = st->name.c_str();  // the copy
    st->vt = v;
    if (v.submit != nullptr) {
      st->own_async = std::make_unique<ProgramAsyncStage>(st);
      st->async = st->own_async.get();
    }
    *out = st;
    return DEPZ_OK;
  });
}

DEPZ_API void depz_stage_release(depz_stage *st) {
  depz::detail::guarded_void([&] {
    depz::detail::release(st);
  });
}

DEPZ_API depz_status depz_stage_info(const depz_stage *st, char *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    if (st == nullptr) return depz::detail::null_argument("st");
    if (st->vt.info == nullptr)
      return depz::detail::write_text("{\"name\": " + depz::detail::json_string(st->name) + "}", buf, cap, needed);
    return depz::detail::call_extension("stage.info", [&] { return st->vt.info(st->vt.user, buf, cap, needed); });
  });
}

}  // extern "C"
