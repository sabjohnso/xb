#pragma once
/// @file
/// Runs independent jobs on several threads.
///
/// Laws (unit/parallel_test.cpp checks them):
///   - parallel_for(count, jobs, f) calls f(i) exactly one time for each i
///     in [0, count), for each jobs >= 1 (jobs 0 is 1).
///   - At most `jobs` calls run at the same time.  With jobs == 1 the calls
///     run in the order of i on the calling thread.
///   - The function returns after the last call.  If a call throws, the
///     function still waits for the running calls, starts no call with an
///     index above the lowest index that threw so far (a claimed index
///     below it always runs), and rethrows the exception of the call with the
///     smallest i that threw.
///   - A job that writes only to its own slot of a vector gives, for each
///     jobs, the same vector.  That is how a driver gets a report that does
///     not depend on the number of the threads: each job has a local
///     result, and the caller reads the results in the order of i.

#include <cstddef>
#include <functional>

namespace xb::suite {

  void
  parallel_for(std::size_t count, std::size_t jobs,
               const std::function<void(std::size_t)>& job);

} // namespace xb::suite
