// xb_relaxng_suite: runs the RELAX NG test suite of James Clark (spectest.xml)
// through xb.  driver.hpp describes the arguments and the exit status.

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
    const auto outcome = run_driver(*options, xb_processor());
    std::cout << outcome.report;
    return outcome.exit_status;
  } else {
    std::cerr << "xb_relaxng_suite: " << std::get<std::string>(parsed) << "\n"
              << usage();
    return exit_error;
  }
}
