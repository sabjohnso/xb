#include "driver.hpp"

#include "expectations.hpp"
#include "report.hpp"
#include "runner.hpp"
#include "spectest.hpp"
#include "suite/file_io.hpp"
#include "suite/flags.hpp"

#include <algorithm>

namespace xb::relaxng_suite {

  namespace {

    const suite::flag_spec flags{{"--spectest", "--expectations", "--work-dir"},
                                 {}};

    // The cases that a run checks: each case for the XML syntax, and the
    // cases with a correct schema for the compact syntax.
    std::vector<test_case>
    cases_of(std::vector<test_case> all, run_variant variant) {
      if (variant == run_variant::compact_syntax) {
        all.erase(std::remove_if(
                      all.begin(), all.end(),
                      [](const test_case& c) { return !c.schema_is_correct; }),
                  all.end());
      }
      return all;
    }

  } // namespace

  std::string
  usage() {
    return "usage: xb_relaxng_suite --spectest <file> --expectations <file> "
           "--work-dir <dir> [--write-expectations]\n";
  }

  std::vector<std::string>
  render(const driver_options& options) {
    return suite::render_flags(
        flags,
        {{"--spectest", options.spectest.string()},
         {"--expectations", options.expectations.string()},
         {"--work-dir", options.work_dir.string()}},
        options.write_expectations);
  }

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments) {
    const auto parsed = suite::parse_flags(arguments, flags);
    if (const auto* ok = std::get_if<suite::parsed_flags>(&parsed)) {
      return driver_options{
          ok->values.at("--spectest"), ok->values.at("--expectations"),
          ok->values.at("--work-dir"), ok->write_expectations};
    } else {
      return std::get<std::string>(parsed);
    }
  }

  std::string_view
  expectations_header_of(run_variant variant) {
    return variant == run_variant::xml ? expectations_header
                                       : compact_expectations_header;
  }

  driver_outcome
  run_driver(const driver_options& options, const processor& proc,
             run_variant variant) {
    return suite::guarded("xb_relaxng_suite", [&] {
      const auto cases = suite::read_file(options.spectest);
      const auto parsed = cases_of(parse_spectest(cases), variant);
      const auto results = run_cases(parsed, proc, options.work_dir);
      const suite::finish_options finish{options.expectations,
                                         options.write_expectations,
                                         expectations_header_of(variant)};
      return suite::finish_run(
          finish, results,
          [&](std::size_t known_failures) {
            return format_summary(parsed.size(), results, known_failures);
          },
          "");
    });
  }

} // namespace xb::relaxng_suite
