// Laws of the parallel loop of the suite drivers (suite/parallel.hpp).

#include "suite/parallel.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace xb::suite;

TEST_CASE("Each index is called exactly one time", "[suite][parallel]") {
  CHECK(rc::check([] {
    const auto count = *rc::gen::inRange<std::size_t>(0, 60);
    const auto jobs = *rc::gen::inRange<std::size_t>(0, 9);
    std::vector<std::atomic<int>> calls(count);
    parallel_for(count, jobs, [&](std::size_t i) { ++calls[i]; });
    for (const auto& c : calls)
      RC_ASSERT(c.load() == 1);
  }));
}

TEST_CASE("The slots of a vector do not depend on the number of jobs",
          "[suite][parallel]") {
  CHECK(rc::check([] {
    const auto count = *rc::gen::inRange<std::size_t>(0, 60);
    const auto jobs = *rc::gen::inRange<std::size_t>(1, 9);
    std::vector<std::size_t> serial(count);
    std::vector<std::size_t> parallel(count);
    parallel_for(count, 1, [&](std::size_t i) { serial[i] = i * i + 1; });
    parallel_for(count, jobs, [&](std::size_t i) { parallel[i] = i * i + 1; });
    RC_ASSERT(serial == parallel);
  }));
}

TEST_CASE("With one job the calls run in order on the calling thread",
          "[suite][parallel]") {
  std::vector<std::size_t> order;
  const auto caller = std::this_thread::get_id();
  bool same_thread = true;
  parallel_for(10, 1, [&](std::size_t i) {
    order.push_back(i);
    same_thread = same_thread && std::this_thread::get_id() == caller;
  });
  CHECK(order == std::vector<std::size_t>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
  CHECK(same_thread);
}

TEST_CASE("At most jobs calls run at the same time", "[suite][parallel]") {
  for (const std::size_t jobs : {1U, 2U, 3U}) {
    std::atomic<int> running{0};
    std::atomic<int> most{0};
    parallel_for(24, jobs, [&](std::size_t) {
      const auto now = ++running;
      int seen = most.load();
      while (now > seen && !most.compare_exchange_weak(seen, now)) {}
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      --running;
    });
    CHECK(static_cast<std::size_t>(most.load()) <= jobs);
  }
}

TEST_CASE("The exception of the smallest index that threw is rethrown",
          "[suite][parallel]") {
  for (const std::size_t jobs : {1U, 4U}) {
    try {
      parallel_for(40, jobs, [](std::size_t i) {
        if (i == 7 || i == 20) throw std::runtime_error(std::to_string(i));
      });
      FAIL("no exception");
    } catch (const std::runtime_error& e) {
      CHECK(std::string(e.what()) == "7");
    }
  }
}

TEST_CASE("For each set of failed indices, the smallest one comes out and each "
          "index below it runs one time",
          "[suite][parallel]") {
  CHECK(rc::check([] {
    const auto count = *rc::gen::inRange<std::size_t>(1, 60);
    const auto jobs = *rc::gen::inRange<std::size_t>(1, 9);
    const auto failed = *rc::gen::container<std::set<std::size_t>>(
        rc::gen::inRange<std::size_t>(0, count));
    std::vector<std::atomic<int>> calls(count);
    std::optional<std::string> message;
    try {
      parallel_for(count, jobs, [&](std::size_t i) {
        ++calls[i];
        if (failed.count(i) != 0) throw std::runtime_error(std::to_string(i));
      });
    } catch (const std::runtime_error& e) { message = e.what(); }
    const std::size_t lowest = failed.empty() ? count : *failed.begin();
    if (failed.empty())
      RC_ASSERT(!message.has_value());
    else
      RC_ASSERT(message == std::to_string(lowest));
    // The lowest failed index and each index below it ran one time.  An
    // index above it ran at most one time.
    for (std::size_t i = 0; i < count; ++i) {
      if (i <= lowest)
        RC_ASSERT(calls[i].load() == 1);
      else
        RC_ASSERT(calls[i].load() <= 1);
    }
  }));
}

TEST_CASE("A call with a smaller index than the failed one is not dropped",
          "[suite][parallel]") {
  // Index 20 throws only after index 7 has started.  Index 7 throws after a
  // short wait.  The exception of index 7 is the one that comes out.
  for (int round = 0; round < 20; ++round) {
    std::atomic<bool> seven_started{false};
    try {
      parallel_for(40, 4, [&](std::size_t i) {
        if (i == 7) {
          seven_started = true;
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
          throw std::runtime_error("7");
        }
        if (i == 20) {
          while (!seven_started)
            std::this_thread::yield();
          throw std::runtime_error("20");
        }
      });
      FAIL("no exception");
    } catch (const std::runtime_error& e) {
      CHECK(std::string(e.what()) == "7");
    }
  }
}

TEST_CASE("Each claimed index below the lowest failed index runs",
          "[suite][parallel]") {
  // Many threads claim indices at the same time.  Each index that is below
  // the lowest failed index must run, whatever the order of the claims.
  // The first call of each thread waits until all threads are inside, so
  // that the threads claim the next indices in one burst.
  constexpr std::size_t threads = 16;
  constexpr std::size_t failing = threads + 12;
  for (int round = 0; round < 2000; ++round) {
    std::vector<std::atomic<bool>> ran(4 * threads);
    std::atomic<std::size_t> inside{0};
    try {
      parallel_for(4 * threads, threads, [&](std::size_t i) {
        ran[i] = true;
        if (i < threads) {
          ++inside;
          while (inside < threads)
            std::this_thread::yield();
        }
        if (i == failing) throw std::runtime_error("x");
      });
      FAIL("no exception");
    } catch (const std::runtime_error&) {}
    for (std::size_t i = 0; i < failing; ++i)
      if (!ran[i]) FAIL("index " << i << " was dropped in round " << round);
  }
}

TEST_CASE("With two jobs two calls are inside at the same time",
          "[suite][parallel]") {
  // Each call waits, with a time limit, until two calls are inside.  A loop
  // that runs the calls one after the other never reaches two.
  std::mutex mutex;
  std::condition_variable both_inside;
  int inside = 0;
  int most = 0;
  parallel_for(2, 2, [&](std::size_t) {
    std::unique_lock<std::mutex> lock(mutex);
    ++inside;
    most = std::max(most, inside);
    both_inside.notify_all();
    both_inside.wait_for(lock, std::chrono::seconds(2),
                         [&] { return inside == 2; });
    --inside;
  });
  CHECK(most == 2);
}

TEST_CASE("No call above the failed index starts after a failure with "
          "several jobs",
          "[suite][parallel]") {
  // Index 0 fails at once.  Each other call takes a long time, so the
  // threads that run them look at the stop flag only after the failure.
  // Thus only the first call of each thread can have started.
  const std::size_t jobs = 4;
  std::mutex mutex;
  std::vector<std::size_t> started;
  CHECK_THROWS_AS(
      parallel_for(1000, jobs,
                   [&](std::size_t i) {
                     {
                       const std::lock_guard<std::mutex> lock(mutex);
                       started.push_back(i);
                     }
                     if (i == 0) throw std::runtime_error("x");
                     std::this_thread::sleep_for(std::chrono::milliseconds(20));
                   }),
      std::runtime_error);
  REQUIRE_FALSE(started.empty());
  CHECK(*std::max_element(started.begin(), started.end()) < jobs);
}

TEST_CASE("No new call starts after an exception with one job",
          "[suite][parallel]") {
  std::vector<std::size_t> called;
  CHECK_THROWS_AS(parallel_for(10, 1,
                               [&](std::size_t i) {
                                 called.push_back(i);
                                 if (i == 3) throw std::runtime_error("x");
                               }),
                  std::runtime_error);
  CHECK(called == std::vector<std::size_t>{0, 1, 2, 3});
}
