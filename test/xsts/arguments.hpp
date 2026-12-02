#pragma once
/// @file
/// The command-line arguments of xb_xsts.
///
/// Laws (unit/arguments_test.cpp checks them):
///   - parse_arguments(render_arguments(o)) == o for each options value o whose
///     values do not start with "--" and whose jobs is at least 1.
///   - Each of --suite, --contributor and --expectations is necessary and
///     takes a value that does not start with "--".  A flag that is given
///     two times, an unknown argument and a missing value give a message
///     that names the flag or the argument.
///   - --jobs is optional.  Its value is a whole number from 1 to 1024
///     (the number of the groups that run at the same time).  Without it,
///     jobs is the default that the caller gives.  Another value gives the
///     message "--jobs needs a whole number from 1 to 1024".
///   - usage() names each flag.
///   - jobs_for_hardware(n) is n for a number n of hardware threads from 1
///     to 1024, 1 for 0 (the system does not know the number), and 1024
///     for a number above 1024.  default_jobs() is jobs_for_hardware of the
///     number of hardware threads of the machine: one job for each hardware
///     thread, from 1 to 1024 (the range that --jobs accepts).

#include <cstddef>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace xb::xsts {

  struct driver_options {
    std::filesystem::path suite; ///< The directory of suite.xml.
    std::string contributor;
    std::filesystem::path expectations;
    bool write_expectations = false;
    std::size_t jobs = 1; ///< The number of groups that run at the same time.

    friend bool
    operator==(const driver_options&, const driver_options&) = default;
  };

  /// The number of jobs for a machine with `hardware_threads` threads (the
  /// value of std::thread::hardware_concurrency, which is 0 when unknown).
  std::size_t
  jobs_for_hardware(unsigned hardware_threads);

  /// One job for each hardware thread of this machine, at least 1.  The
  /// executable of the run of the generated code uses it without --jobs.
  std::size_t
  default_jobs();

  /// The usage text of the command.
  std::string
  usage();

  /// The arguments that give `options` (the inverse of parse_arguments).
  std::vector<std::string>
  render_arguments(const driver_options& options);

  /// The options that `arguments` (without the program name) give, or a
  /// message that says what is wrong.  `default_jobs` is the value of jobs
  /// when --jobs is absent.
  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments,
                  std::size_t default_jobs = 1);

} // namespace xb::xsts
