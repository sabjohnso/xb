#pragma once

// The growth of the cost of an operation between two input sizes, for tests
// that check a cost class without a work counter in production code.
//
// A test runs the operation on a small and on a large input and compares the
// ratio of the times with a bound.  The bound lies near the geometric middle
// of the ratio of the expected cost class and the ratio of the cost class of
// the defect.  Example: for a large input 8 times the small one, a linear
// operation gives a ratio near 8, a quadratic one near 64 and a cubic one
// near 512.  A bound of 22 separates linear from quadratic, and a bound of
// 180 separates quadratic from cubic.
//
// Both runs pay the same constant factor per step, so the ratio is more
// stable than a time.  But the ratio is not exact: the cache and the
// allocator change the cost per step with the input size.  Each test records
// the ratio that it measured, for the fixed code and for the defect, next to
// its bound.  Each time is the best of several runs, which removes most of
// the noise of a busy machine.  One call of the operation must take well
// over a millisecond for the small input, so that the clock and the
// scheduler do not decide the result.  The operation of a test repeats its
// work to reach that time.

#include <algorithm>
#include <chrono>
#include <functional>

namespace growth_ratio {

  // The shortest time in seconds of `runs` calls of `operation`.  One call
  // that is not timed comes first: it loads the code and the data into the
  // cache.
  inline double
  best_seconds(const std::function<void()>& operation, int runs = 5) {
    operation();
    double best = 0;
    for (int run = 0; run < runs; ++run) {
      const auto start = std::chrono::steady_clock::now();
      operation();
      const std::chrono::duration<double> elapsed =
          std::chrono::steady_clock::now() - start;
      best = run == 0 ? elapsed.count() : std::min(best, elapsed.count());
    }
    return best;
  }

  // The ratio of the best time of `large` to the best time of `small`.
  inline double
  of(const std::function<void()>& small, const std::function<void()>& large) {
    const double small_time = std::max(best_seconds(small), 1e-9);
    return best_seconds(large) / small_time;
  }

} // namespace growth_ratio
