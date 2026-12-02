#include "suite/parallel.hpp"

#include <algorithm>
#include <atomic>
#include <exception>
#include <limits>
#include <mutex>
#include <thread>
#include <vector>

namespace xb::suite {

  namespace {

    // The failure with the smallest index.  A claimed index runs unless it
    // is greater than the lowest failed index so far.
    class failures {
    public:
      void
      record(std::size_t index, std::exception_ptr error) {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!error_ || index < index_) {
          index_ = index;
          error_ = std::move(error);
          lowest_ = index;
        }
      }

      bool
      skips(std::size_t index) const {
        return index > lowest_;
      }

      void
      rethrow() const {
        if (error_) std::rethrow_exception(error_);
      }

    private:
      std::mutex mutex_;
      std::atomic<std::size_t> lowest_{std::numeric_limits<std::size_t>::max()};
      std::size_t index_ = 0;
      std::exception_ptr error_;
    };

    void
    work(std::atomic<std::size_t>& next, std::size_t count,
         const std::function<void(std::size_t)>& job, failures& failed) {
      for (auto i = next.fetch_add(1); i < count && !failed.skips(i);
           i = next.fetch_add(1)) {
        try {
          job(i);
        } catch (...) { failed.record(i, std::current_exception()); }
      }
    }

  } // namespace

  void
  parallel_for(std::size_t count, std::size_t jobs,
               const std::function<void(std::size_t)>& job) {
    std::atomic<std::size_t> next{0};
    failures failed;
    const auto threads = std::min(std::max<std::size_t>(jobs, 1), count);
    if (threads <= 1) {
      work(next, count, job, failed);
    } else {
      std::vector<std::thread> pool;
      for (std::size_t t = 0; t < threads; ++t)
        pool.emplace_back(work, std::ref(next), count, std::cref(job),
                          std::ref(failed));
      for (auto& thread : pool)
        thread.join();
    }
    failed.rethrow();
  }

} // namespace xb::suite
