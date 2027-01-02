// SPDX-License-Identifier: Apache-2.0
//
// Work that cannot say how far it is (an engine that opens, a camera's driver, a system call) on a thread
// of its own, so that the thread of the call can go on telling and asking (common/progress.hpp). Only for
// a call somebody listens to: without a listener the work runs where it always did. Internal.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <pthread.h>
#endif

#include "common/pin_library.hpp"
#include "common/progress.hpp"
#include "common/thread_name.hpp"

namespace depz::progress {

// The state the two threads share. It outlives the call when the work is left behind.
class Beside {
 public:
  Beside() = default;
  Beside(const Beside &) = delete;
  Beside &operator=(const Beside &) = delete;

  // Starts work() on a thread named `name`. self: this object's owner, which the thread shares.
  static void start(const std::shared_ptr<Beside> &self, threads::Name name, std::function<void()> work) {
    auto *body = new Body{self, name, std::move(work)};
#if defined(_WIN32)
    try {
      self->thread_ = std::thread([body] { run(body); });
    } catch (...) {
      delete body;
      throw;
    }
#else
    // 8 MB as a main thread has: engines read models by recursion, and a second thread gets 512 KB on
    // macOS and 1 MB on Android.
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 8u << 20);
    const int failed = pthread_create(&self->thread_, &attr, [](void *b) -> void * {
      run(static_cast<Body *>(b));
      return nullptr;
    }, body);
    pthread_attr_destroy(&attr);
    if (failed != 0) {
      delete body;
      throw std::runtime_error("a thread could not be started");
    }
#endif
    self->started_ = true;
  }

  // Waits for the end of the work; asked() (without the lock) every kSlice and after each wake(). false: it
  // said no, the work still runs: join() or leave() then.
  template <class Asked>
  bool wait(Asked asked) {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!done_) {
      changed_.wait_for(lock, kSlice, [&] { return done_ || woken_; });
      if (done_) break;
      woken_ = false;
      lock.unlock();
      const bool on = asked();
      lock.lock();
      if (!on) return done_;
    }
    return true;
  }
  // From the work: the waiting thread asks at once.
  void wake() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      woken_ = true;
    }
    changed_.notify_all();
  }
  // The work's end, and what it threw, thrown here.
  void join() {
    end_thread();
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
  }
  // Nobody waits: the work ends alone, with the library kept in the process. A process that ends before it
  // waits for it at its exit, kLeftFor at most: an engine crashes when the libraries it works with are taken
  // down under it. For work of seconds only. Not on Windows: a process's end stops its threads before anything is taken down.
  static void leave(const std::shared_ptr<Beside> &self) {
    detail::pin_library();
#if defined(_WIN32)
    self->thread_.detach();
    self->started_ = false;
#else
    {
      const std::lock_guard<std::mutex> lock(left().mutex);
      left().all.push_back(self);
    }
    std::atexit(&Beside::at_exit);  // at every leave: the last ones registered run first
#endif
  }

 private:
#if !defined(_WIN32)
  static constexpr std::chrono::seconds kLeftFor{30};
  struct Left {
    std::mutex mutex;
    std::vector<std::shared_ptr<Beside>> all;
  };
  static Left &left() {
    static Left *const kept = new Left;  // never taken down: at_exit reads it
    return *kept;
  }
  static void at_exit() {
    std::vector<std::shared_ptr<Beside>> all;
    {
      const std::lock_guard<std::mutex> lock(left().mutex);
      all.swap(left().all);
    }
    const auto until = std::chrono::steady_clock::now() + kLeftFor;
    for (const auto &b : all)
      if (b->wait([&] { return std::chrono::steady_clock::now() < until; })) b->end_thread();
  }
#endif
  struct Body {
    std::shared_ptr<Beside> self;
    threads::Name name;
    std::function<void()> work;
  };
  static void run(Body *raw) {
    const std::unique_ptr<Body> body(raw);
    const threads::Named thread_name(body->name);
    std::exception_ptr error;
    try {
      body->work();
    } catch (...) {
      error = std::current_exception();
    }
    body->work = nullptr;  // what it holds goes before the end is told
    {
      const std::lock_guard<std::mutex> lock(body->self->mutex_);
      body->self->error_ = error;
      body->self->done_ = true;
    }
    body->self->changed_.notify_all();
  }
  void end_thread() {
    if (!started_) return;
    started_ = false;
#if defined(_WIN32)
    thread_.join();
#else
    pthread_join(thread_, nullptr);
#endif
  }

  std::mutex mutex_;
  std::condition_variable changed_;
  bool done_ = false, woken_ = false, started_ = false;
  std::exception_ptr error_;
#if defined(_WIN32)
  std::thread thread_;
#else
  pthread_t thread_{};
#endif
};

// work() beside `t` going on; both are over when it returns, also after a cancel (t.cancelled()). What it
// throws is thrown here. Nobody listens (or a browser, which has no threads): work() on this thread.
// asked(): what is told while the work runs; false ends the telling. work(wake): wake() makes it asked at once.
template <class Work, class Asked>
void beside(Teller &t, threads::Name name, Work work, Asked asked) {
#if !defined(__EMSCRIPTEN__)
  if (t.listens() && !t.cancelled()) {
    const auto b = std::make_shared<Beside>();
    Beside::start(b, name, [&work, own = b.get()] { work([own] { own->wake(); }); });
    try {
      b->wait(asked);
    } catch (...) {  // the program's function threw: not before the work is over, which uses what this call holds
      const std::exception_ptr thrown = std::current_exception();
      try {
        b->join();
      } catch (...) {
      }
      std::rethrow_exception(thrown);
    }
    b->join();
    return;
  }
#endif
  work([] {});
}
template <class Work>
void beside(Teller &t, threads::Name name, Work work) {
  beside(t, name, [&work](const auto &) { work(); }, [&t] { return t.going(); });
}

}  // namespace depz::progress
