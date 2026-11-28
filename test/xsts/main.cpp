// xb_xsts: runs the W3C XML Schema Test Suite tests of one contributor
// through xb.  arguments.hpp describes the arguments, and driver.hpp the
// exit status.

#include "arguments.hpp"
#include "driver.hpp"
#include "xb_processor.hpp"

#include <iostream>
#include <string>
#include <variant>
#include <vector>

int
main(int argc, char** argv) {
  using namespace xb::xsts;
  const auto parsed =
      parse_arguments(std::vector<std::string>(argv + 1, argv + argc));
  if (const auto* options = std::get_if<driver_options>(&parsed)) {
    const auto outcome =
        run_driver(*options, xb_configuration(), xb_processor());
    std::cout << outcome.report;
    return outcome.exit_status;
  } else {
    std::cerr << "xb_xsts: " << std::get<std::string>(parsed) << "\n"
              << usage();
    return exit_error;
  }
}
