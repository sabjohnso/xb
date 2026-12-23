#include "driver.hpp"

#include "catalog.hpp"
#include "expectations.hpp"
#include "report.hpp"
#include "runner.hpp"
#include "suite/flags.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace xb::xmlconf_suite {

  namespace {

    const suite::flag_spec flags{{"--suite", "--part", "--expectations"},
                                 {"--manifest"}};

    std::vector<conformance_test>
    tests_of_part(const driver_options& options) {
      const auto all = read_catalog(options.suite / "xmlconf.xml");
      std::vector<conformance_test> in_part;
      std::copy_if(all.begin(), all.end(), std::back_inserter(in_part),
                   [&](const conformance_test& t) {
                     return t.part == options.part && is_selected(t);
                   });
      if (in_part.empty()) {
        throw std::runtime_error("the part " + options.part +
                                 " has no selected test");
      } else {
        return in_part;
      }
    }

  } // namespace

  std::string
  usage() {
    return "usage: xb_xmlconf_suite --suite <xmlconf directory> --part <name> "
           "--expectations <file> [--manifest <file>] [--write-expectations]\n";
  }

  std::vector<std::string>
  render(const driver_options& options) {
    auto args =
        suite::render_flags(flags,
                            {{"--suite", options.suite.string()},
                             {"--part", options.part},
                             {"--expectations", options.expectations.string()}},
                            options.write_expectations);
    if (!options.manifest.empty())
      args.insert(args.begin(), {"--manifest", options.manifest.string()});
    return args;
  }

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments) {
    const auto parsed = suite::parse_flags(arguments, flags);
    if (const auto* ok = std::get_if<suite::parsed_flags>(&parsed)) {
      return driver_options{
          ok->values.at("--suite"), ok->values.at("--part"),
          ok->values.at("--expectations"), ok->write_expectations,
          ok->values.contains("--manifest") ? ok->values.at("--manifest") : ""};
    } else {
      return std::get<std::string>(parsed);
    }
  }

  driver_outcome
  run_driver(const driver_options& options, const processor& proc) {
    return suite::guarded("xb_xmlconf_suite", [&] {
      const auto selected = tests_of_part(options);
      const auto results = run_tests(
          selected, proc,
          options.manifest.empty() ? fixtures{}
                                   : fixtures(options.suite, options.manifest));
      const suite::finish_options finish{options.expectations,
                                         options.write_expectations,
                                         expectations_header};
      return suite::finish_run(
          finish, results,
          [&](std::size_t known_failures) {
            return format_summary(options.part, selected, results,
                                  known_failures);
          },
          format_reasons(results));
    });
  }

} // namespace xb::xmlconf_suite
