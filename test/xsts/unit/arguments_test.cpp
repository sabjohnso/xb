// Laws of the command-line arguments (arguments.hpp).

#include "arguments.hpp"

#include "xsts_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace xb::xsts;

namespace {

  // The arguments that give `options`, in a random order.
  std::vector<std::string>
  render(const driver_options& options) {
    std::vector<std::vector<std::string>> parts = {
        {"--suite", options.suite.string()},
        {"--contributor", options.contributor},
        {"--expectations", options.expectations.string()},
    };
    parts.push_back({"--jobs", std::to_string(options.jobs)});
    if (options.write_expectations) parts.push_back({"--write-expectations"});
    std::vector<std::string> arguments;
    for (const auto& part : xb::xsts::testing::shuffled(parts))
      arguments.insert(arguments.end(), part.begin(), part.end());
    return arguments;
  }

  using xb::xsts::testing::gen_flag_value;

  std::string
  message_of(const std::vector<std::string>& arguments) {
    const auto parsed = parse_arguments(arguments);
    const auto* message = std::get_if<std::string>(&parsed);
    return message == nullptr ? std::string() : *message;
  }

} // namespace

TEST_CASE("The arguments of a set of options read back as the options",
          "[xsts][arguments]") {
  CHECK(rc::check([] {
    driver_options options;
    options.suite = *gen_flag_value();
    options.contributor = *gen_flag_value();
    options.expectations = *gen_flag_value();
    options.write_expectations = *rc::gen::arbitrary<bool>();
    options.jobs = *rc::gen::inRange<std::size_t>(1, 1025);
    const auto parsed = parse_arguments(render(options));
    RC_ASSERT(std::holds_alternative<driver_options>(parsed));
    RC_ASSERT(std::get<driver_options>(parsed) == options);
    // The library renders the same options, in the order of the flags.
    const auto again = parse_arguments(render_arguments(options));
    RC_ASSERT(std::holds_alternative<driver_options>(again));
    RC_ASSERT(std::get<driver_options>(again) == options);
  }));
}

TEST_CASE("Without --jobs the jobs are the default of the caller",
          "[xsts][arguments]") {
  const std::vector<std::string> arguments = {
      "--suite", "s", "--contributor", "c", "--expectations", "e"};
  CHECK(std::get<driver_options>(parse_arguments(arguments)).jobs == 1U);
  CHECK(std::get<driver_options>(parse_arguments(arguments, 16)).jobs == 16U);
  auto with_jobs = arguments;
  with_jobs.insert(with_jobs.end(), {"--jobs", "3"});
  CHECK(std::get<driver_options>(parse_arguments(with_jobs, 16)).jobs == 3U);
}

TEST_CASE("A value of --jobs that is not a whole number from 1 to 1024 is "
          "refused",
          "[xsts][arguments]") {
  for (const auto* bad : {"0", "-1", "1025", "x", "1x", "", "2.5", "+3"}) {
    INFO(bad);
    CHECK(message_of({"--suite", "s", "--contributor", "c", "--expectations",
                      "e", "--jobs", bad}) ==
          "--jobs needs a whole number from 1 to 1024");
  }
}

TEST_CASE("Bad arguments give a message that names the problem",
          "[xsts][arguments]") {
  CHECK(message_of({}) ==
        "--suite, --contributor and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--contributor", "c"}) ==
        "--suite, --contributor and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--contributor", "c", "--expectations"}) ==
        "--expectations needs a value");
  CHECK(message_of({"--suite", "--contributor", "c", "--expectations", "e"}) ==
        "--suite needs a value");
  CHECK(message_of({"--suite", "s", "--contributor", "c", "--expectations", "e",
                    "--x"}) == "unknown argument --x");
  CHECK(message_of({"--suite", "a", "--suite", "b", "--contributor", "c",
                    "--expectations", "e"}) == "--suite is given two times");
}

TEST_CASE("The jobs for a number of hardware threads are that number, from 1 "
          "to 1024",
          "[xsts][arguments]") {
  CHECK(jobs_for_hardware(0) == 1U);
  CHECK(jobs_for_hardware(1) == 1U);
  CHECK(jobs_for_hardware(96) == 96U);
  CHECK(jobs_for_hardware(1024) == 1024U);
  CHECK(jobs_for_hardware(1025) == 1024U);
  CHECK(jobs_for_hardware(4000000000U) == 1024U);
  CHECK(rc::check([] {
    const auto threads = *rc::gen::inRange<unsigned>(1, 1025);
    RC_ASSERT(jobs_for_hardware(threads) == threads);
  }));
}

TEST_CASE("The default jobs are one for each hardware thread of the machine, "
          "and --jobs accepts that number",
          "[xsts][arguments]") {
  const auto jobs = default_jobs();
  CHECK(jobs == jobs_for_hardware(std::thread::hardware_concurrency()));
  CHECK(jobs >= 1U);
  CHECK(jobs <= 1024U);
  // The value is in the range that --jobs accepts.
  CHECK(std::holds_alternative<driver_options>(
      parse_arguments({"--suite", "s", "--contributor", "c", "--expectations",
                       "e", "--jobs", std::to_string(jobs)})));
}

TEST_CASE("The usage text names each flag", "[xsts][arguments]") {
  const auto text = usage();
  for (const auto* flag :
       {"--suite", "--contributor", "--expectations", "--write-expectations"})
    CHECK(text.find(flag) != std::string::npos);
}
