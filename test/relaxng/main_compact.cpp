// xb_relaxng_compact_suite: runs the correct schemas of the RELAX NG test
// suite of James Clark (spectest.xml) through xb after a round trip through
// the compact syntax: xb writes each schema as RNC, reads the RNC again, and
// checks the same documents.  driver.hpp describes the arguments and the exit
// status.

#include "driver.hpp"
#include "xb_processor.hpp"

#include <iostream>
#include <string>
#include <variant>
#include <vector>

int
main(int argc, char** argv) {
  using namespace xb::relaxng_suite;
  const auto parsed =
      parse_arguments(std::vector<std::string>(argv + 1, argv + argc));
  if (const auto* options = std::get_if<driver_options>(&parsed)) {
    const auto outcome = run_driver(*options, xb_compact_processor(),
                                    run_variant::compact_syntax);
    std::cout << outcome.report;
    return outcome.exit_status;
  } else {
    std::cerr << "xb_relaxng_compact_suite: " << std::get<std::string>(parsed)
              << "\n"
              << usage();
    return exit_error;
  }
}
