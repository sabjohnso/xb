// The checking program of the codegen processor, built with the real
// compiler: the statuses of a program without a binding (program_source.hpp).

#include "codegen_processor.hpp"
#include "codegen_toolchain.hpp"
#include "program_source.hpp"
#include "subprocess.hpp"
#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

using namespace xb::xsts;
using xb::suite::testing::scratch_directory;

namespace {

  namespace fs = std::filesystem;

  // The program that has no binding, built one time.
  class no_binding_program {
  public:
    no_binding_program() {
      xb::suite::write_file(scratch_.path() / "main.cpp",
                            program_source({}, {}));
      built_ =
          run_command(compile_command(build_toolchain(), scratch_.path())) == 0;
    }

    bool
    built() const {
      return built_;
    }

    // The status of the program for a document, with its standard error.
    int
    run(const std::string& document, std::string& errors) const {
      xb::suite::write_file(scratch_.path() / "doc.xml", document);
      const auto status = run_command(
          shell_quote((scratch_.path() / "program").string()) + " " +
          shell_quote((scratch_.path() / "doc.xml").string()) +
          " > /dev/null 2> " +
          shell_quote((scratch_.path() / "err.txt").string()));
      errors = read_text_or_empty(scratch_.path() / "err.txt");
      return status;
    }

    int
    run_without_argument() const {
      return run_command(shell_quote((scratch_.path() / "program").string()) +
                         " > /dev/null 2> /dev/null");
    }

  private:
    scratch_directory scratch_;
    bool built_ = false;
  };

} // namespace

TEST_CASE("A program without a binding gives the status for no binding, for "
          "an exception while reading, and for a wrong usage",
          "[xsts][program_build]") {
  const no_binding_program program;
  REQUIRE(program.built());
  std::string errors;
  CHECK(program.run("<root/>", errors) == program_exit_no_binding);
  CHECK(errors == "no binding for the root element root\n");
  CHECK(program.run("<root", errors) == program_exit_exception);
  CHECK(errors.rfind("reading failed: ", 0) == 0U);
  CHECK(program.run_without_argument() == program_exit_usage);
}
