// Laws of the end of a run (suite/finish.hpp).

#include "suite/finish.hpp"

#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"
#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <stdexcept>
#include <string>
#include <vector>

using namespace xb::suite;
using namespace xb::suite::testing;

namespace {

  const std::string header = "# h\n";

  summary_function
  summary() {
    return [](std::size_t known) {
      return "summary " + std::to_string(known) + "\n";
    };
  }

  finish_options
  options_for(const scratch_directory& scratch, bool write) {
    return {scratch.path() / "expectations.txt", write, header};
  }

  const std::vector<test_result> one_failure{
      {"a", verdict::valid, verdict::invalid, "why it fails\nmore"},
      {"b", verdict::valid, verdict::valid, ""}};

} // namespace

TEST_CASE("Without a file each failure is a difference", "[suite][finish]") {
  const scratch_directory scratch;
  const auto outcome =
      finish_run(options_for(scratch, false), one_failure, summary(), "x\n");
  CHECK(outcome.exit_status == exit_differences);
  CHECK(outcome.report ==
        "summary 0\nx\nregression: a: expected valid, got invalid: why it "
        "fails\nmore\n");
}

TEST_CASE("The write mode writes the file, and the check mode then matches",
          "[suite][finish]") {
  const scratch_directory scratch;
  const auto written =
      finish_run(options_for(scratch, true), one_failure, summary(), "x\n");
  CHECK(written.exit_status == exit_match);
  CHECK(written.report == "summary 1\nx\nwrote " +
                              (scratch.path() / "expectations.txt").string() +
                              "\n");
  CHECK(read_file(scratch.path() / "expectations.txt") ==
        "# h\na\tinvalid\tuntriaged: why it fails\n");
  const auto checked =
      finish_run(options_for(scratch, false), one_failure, summary(), "");
  CHECK(checked.exit_status == exit_match);
  CHECK(checked.report == "summary 1\n");
}

TEST_CASE("After the write mode the check mode matches for each results",
          "[suite][finish]") {
  CHECK(rc::check([] {
    const scratch_directory scratch;
    const auto results = *gen_results();
    const auto written =
        finish_run(options_for(scratch, true), results, summary(), "");
    RC_ASSERT(written.exit_status == exit_match);
    const auto checked =
        finish_run(options_for(scratch, false), results, summary(), "");
    RC_ASSERT(checked.exit_status == exit_match);
  }));
}

TEST_CASE("The write mode keeps the reason that a person wrote",
          "[suite][finish]") {
  const scratch_directory scratch;
  write_file(scratch.path() / "expectations.txt", "a\tinvalid\tmy reason\n");
  finish_run(options_for(scratch, true), one_failure, summary(), "");
  CHECK(read_file(scratch.path() / "expectations.txt") ==
        "# h\na\tinvalid\tmy reason\n");
}

TEST_CASE("A bad expectations file is an error with the path",
          "[suite][finish]") {
  const scratch_directory scratch;
  const auto file = scratch.path() / "expectations.txt";
  write_file(file, "a\tmaybe\tr\n");
  const auto outcome = guarded("prog", [&] {
    return finish_run(options_for(scratch, false), one_failure, summary(), "");
  });
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report ==
        "prog: " + file.string() +
            ": expectations file, line 1: unknown verdict \"maybe\"\n");
}

TEST_CASE("The guard turns an exception into the exit status 2",
          "[suite][finish]") {
  const auto outcome = guarded(
      "prog", []() -> driver_outcome { throw std::runtime_error("boom"); });
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report == "prog: boom\n");
  const auto fine = guarded("prog", [] { return driver_outcome{0, "ok"}; });
  CHECK(fine.exit_status == 0);
  CHECK(fine.report == "ok");
}
