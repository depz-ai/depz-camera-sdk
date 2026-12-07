// SPDX-License-Identifier: Apache-2.0
//
// OpenCV's thread pool (its pthreads backend on Linux: getNumThreads() - 1 workers, started at
// the first parallel_for_ and kept for the life of the process), started once, under the
// process's own name: a pool first started from one of the library's named threads would carry
// that name (Linux gives a new thread its creator's), e.g. 55 threads called depz-pipeline on
// a 56-CPU machine, after every release. Called before the first of libdepz's threads takes
// its name (depz::threads::Named) and when another library of the SDK takes libdepz's image
// operations (depz_internal_image_ops). OpenCV is in libdepz alone (CMakeLists.txt).
// Other systems give a new thread no name of its creator's: nothing to do there.
#if defined(__linux__)
#include <algorithm>
#include <mutex>

#include <opencv2/core.hpp>
#include <opencv2/core/utility.hpp>

#include "common/thread_name.hpp"

namespace depz::threads {
namespace {

void start_opencv_pool() noexcept {
  static std::once_flag once;
  try {
    std::call_once(once, [] {
      const Neutral neutral;
      const int n = std::max(2, cv::getNumThreads());
      cv::parallel_for_(cv::Range(0, n), [](const cv::Range &) {}, n);
    });
  } catch (...) {  // best effort: the pool then starts at OpenCV's first parallel call
  }
}

[[maybe_unused]] const bool hooked = (start_pools = &start_opencv_pool, true);

}  // namespace
}  // namespace depz::threads
#endif
