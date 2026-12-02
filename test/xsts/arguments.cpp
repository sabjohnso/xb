#include "arguments.hpp"

#include "suite/flags.hpp"

#include <algorithm>
#include <charconv>
#include <map>
#include <thread>

namespace xb::xsts {

  namespace {

    constexpr std::size_t max_jobs = 1024;

    const suite::flag_spec flags{{"--suite", "--contributor", "--expectations"},
                                 {"--jobs"}};

    // The number that `text` writes, from 1 to max_jobs, or 0.
    std::size_t
    jobs_from(const std::string& text) {
      std::size_t number = 0;
      const auto end = text.data() + text.size();
      const auto [stop, error] = std::from_chars(text.data(), end, number);
      return error == std::errc() && stop == end && number >= 1 &&
                     number <= max_jobs
                 ? number
                 : 0;
    }

    std::variant<driver_options, std::string>
    options_from(const suite::parsed_flags& parsed, std::size_t default_jobs) {
      auto value = [&](const char* flag) { return parsed.values.at(flag); };
      const auto jobs = parsed.values.find("--jobs");
      driver_options options{value("--suite"), value("--contributor"),
                             value("--expectations"), parsed.write_expectations,
                             default_jobs};
      if (jobs == parsed.values.end()) {
        return options;
      } else if (jobs_from(jobs->second) != 0) {
        options.jobs = jobs_from(jobs->second);
        return options;
      } else {
        return std::string("--jobs needs a whole number from 1 to 1024");
      }
    }

  } // namespace

  std::size_t
  jobs_for_hardware(unsigned hardware_threads) {
    return std::clamp<std::size_t>(hardware_threads, 1, max_jobs);
  }

  std::size_t
  default_jobs() {
    return jobs_for_hardware(std::thread::hardware_concurrency());
  }

  std::string
  usage() {
    return "usage: xb_xsts --suite <dir> --contributor <name> "
           "--expectations <file> [--jobs <n>] [--write-expectations]\n";
  }

  std::vector<std::string>
  render_arguments(const driver_options& options) {
    return suite::render_flags(
        flags,
        {{"--suite", options.suite.string()},
         {"--contributor", options.contributor},
         {"--expectations", options.expectations.string()},
         {"--jobs", std::to_string(options.jobs)}},
        options.write_expectations);
  }

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments,
                  std::size_t default_jobs) {
    const auto parsed = suite::parse_flags(arguments, flags);
    if (const auto* ok = std::get_if<suite::parsed_flags>(&parsed)) {
      return options_from(*ok, default_jobs);
    } else {
      return std::get<std::string>(parsed);
    }
  }

} // namespace xb::xsts
