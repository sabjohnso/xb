// xb_xsts_codegen: runs the W3C XML Schema Test Suite tests of one
// contributor through the code that xb generates (codegen_processor.hpp).
// arguments.hpp describes the arguments, and driver.hpp the exit status.
// Without --jobs the run uses one job for each hardware thread.

#include "arguments.hpp"
#include "codegen_processor.hpp"
#include "codegen_toolchain.hpp"
#include "driver.hpp"

#include <iostream>
#include <string>
#include <variant>
#include <vector>

int
main(int argc, char** argv) {
  using namespace xb::xsts;
  const auto parsed = parse_arguments(
      std::vector<std::string>(argv + 1, argv + argc), default_jobs());
  if (const auto* options = std::get_if<driver_options>(&parsed)) {
    const auto outcome = run_driver(*options, codegen_configuration(),
                                    codegen_processor(build_toolchain()));
    std::cout << outcome.report;
    return outcome.exit_status;
  } else {
    std::cerr << "xb_xsts_codegen: " << std::get<std::string>(parsed) << "\n"
              << usage();
    return exit_error;
  }
}
