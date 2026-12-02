// Behavior of the xb_xsts command (driver.hpp) on a small fixture suite,
// with a fake processor.

#include "driver.hpp"

#include "fake_processor.hpp"
#include "suite/expectations.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

#ifndef XB_XSTS_TEST_DATA_DIR
#error "XB_XSTS_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xsts;
  using xb::suite::expectations;
  using xb::suite::is_untriaged;
  using xb::suite::parse_expectations;
  using xb::xsts::testing::fake_processor;

  const fs::path data = fs::path(XB_XSTS_TEST_DATA_DIR).lexically_normal();
  const fs::path suite = data / "suite";
  const configuration config{{"1.1"}, {"accepted"}};

  // The verdicts of an XSD 1.1 processor on the files of mini.testSet.
  const fake_processor proc({{data / "root.xsd", verdict::valid},
                             {data / "valid.xml", verdict::valid},
                             {data / "invalid.xml", verdict::invalid},
                             {data / "unresolved.xsd", verdict::invalid}});

  driver_options
  mini_options(fs::path expectations) {
    return {suite, "mini", std::move(expectations), false};
  }

  driver_outcome
  run(const driver_options& options) {
    return run_driver(options, config, proc);
  }

  // A directory for the files that the tests write, which no other process
  // uses.  The destructor removes it.
  class scratch_directory {
  public:
    scratch_directory()
        : path_(fs::temp_directory_path() /
                ("xb_xsts_driver_test_" + std::to_string(::getpid()))) {
      fs::create_directories(path_);
    }

    ~scratch_directory() {
      std::error_code ignored;
      fs::remove_all(path_, ignored);
    }

    scratch_directory(const scratch_directory&) = delete;
    scratch_directory&
    operator=(const scratch_directory&) = delete;

    fs::path
    file(const std::string& name) const {
      return path_ / name;
    }

  private:
    fs::path path_;
  };

  std::string
  read(const fs::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  }

  const std::string mini_summary =
      "mini: 6 tests, 4 passed, 2 known failures, 1 skipped\n"
      "  skipped, status: 1\n";

  // The failing tests of the two test sets, in the order of suite.xml.
  const std::string mini_regressions =
      "regression: mini/mini.testSet#g1/invalid: expected valid, got "
      "invalid: instance detail\n"
      "regression: mini/mini2.testSet#h1/invalid: expected valid, got "
      "invalid: instance detail\n";

} // namespace

TEST_CASE("A run that matches the expectations file has exit status 0",
          "[xsts][driver]") {
  const auto outcome = run(mini_options(suite / "mini.txt"));
  CHECK(outcome.exit_status == exit_match);
  CHECK(outcome.report == mini_summary);
}

TEST_CASE("A run for generated code skips the tests that expect invalid, with "
          "a counted reason",
          "[xsts][driver]") {
  auto generated = config;
  generated.only_expected_valid = true;
  const auto outcome =
      run_driver(mini_options(suite / "mini.txt"), generated, proc);
  CHECK(outcome.exit_status == exit_match);
  CHECK(outcome.report ==
        "mini: 5 tests, 3 passed, 2 known failures, 2 skipped\n"
        "  skipped, not applicable to generated code: 1\n"
        "  skipped, status: 1\n");
}

TEST_CASE("The report is the same for each number of jobs", "[xsts][driver]") {
  for (const std::size_t jobs : {1U, 2U, 8U}) {
    auto options = mini_options(suite / "mini.txt");
    options.jobs = jobs;
    const auto outcome = run(options);
    CHECK(outcome.exit_status == exit_match);
    CHECK(outcome.report == mini_summary);
  }
}

TEST_CASE("A missing expectations file makes each failure a regression",
          "[xsts][driver]") {
  const auto outcome = run(mini_options(suite / "no-such-file.txt"));
  CHECK(outcome.exit_status == exit_differences);
  CHECK(outcome.report ==
        "mini: 6 tests, 4 passed, 0 known failures, 1 skipped\n"
        "  skipped, status: 1\n" +
            mini_regressions);
}

TEST_CASE("The full report lists the test sets in the order of suite.xml for "
          "each number of jobs",
          "[xsts][driver]") {
  for (const std::size_t jobs : {1U, 2U, 8U}) {
    INFO("jobs " << jobs);
    auto options = mini_options(suite / "no-such-file.txt");
    options.jobs = jobs;
    const auto outcome = run(options);
    CHECK(outcome.exit_status == exit_differences);
    CHECK(outcome.report ==
          "mini: 6 tests, 4 passed, 0 known failures, 1 skipped\n"
          "  skipped, status: 1\n" +
              mini_regressions);
  }
}

TEST_CASE("A test set that cannot be parsed is an error that names it, for "
          "each number of jobs",
          "[xsts][driver]") {
  for (const std::size_t jobs : {1U, 2U, 8U}) {
    INFO("jobs " << jobs);
    auto options = mini_options(suite / "mini.txt");
    options.suite = data / "suite-bad-second";
    options.jobs = jobs;
    const auto outcome = run(options);
    CHECK(outcome.exit_status == exit_error);
    CHECK(outcome.report.rfind("xb_xsts: mini/broken.testSet: ", 0) == 0);
  }
}

TEST_CASE("A stale entry is a difference", "[xsts][driver]") {
  const auto outcome = run(mini_options(suite / "mini-stale.txt"));
  CHECK(outcome.exit_status == exit_differences);
  CHECK(outcome.report == mini_summary +
                              "stale entry: mini/mini.testSet#g9/gone: the "
                              "file lists a test that did not run\n");
}

TEST_CASE("A written expectations file matches the next run",
          "[xsts][driver]") {
  const scratch_directory scratch;
  const auto file = scratch.file("mini.txt");
  auto options = mini_options(file);
  options.write_expectations = true;
  const auto written = run(options);
  CHECK(written.exit_status == exit_match);
  CHECK(written.report == mini_summary + "wrote " + file.string() + "\n");
  const auto entries = parse_expectations(read(file));
  REQUIRE(entries.size() == 2U);
  for (const auto& [id, failure] : entries) {
    CHECK((id == "mini/mini.testSet#g1/invalid" ||
           id == "mini/mini2.testSet#h1/invalid"));
    CHECK(failure.actual == verdict::invalid);
    CHECK(is_untriaged(failure.reason));
  }

  options.write_expectations = false;
  CHECK(run(options).exit_status == exit_match);
}

TEST_CASE("Writing keeps the reasons of the previous file", "[xsts][driver]") {
  const scratch_directory scratch;
  const auto file = scratch.file("mini.txt");
  fs::copy_file(suite / "mini.txt", file);
  auto options = mini_options(file);
  options.write_expectations = true;
  REQUIRE(run(options).exit_status == exit_match);
  CHECK(parse_expectations(read(file)) ==
        expectations{
            {"mini/mini.testSet#g1/invalid", {verdict::invalid, "fixture"}},
            {"mini/mini2.testSet#h1/invalid", {verdict::invalid, "fixture"}}});
}

TEST_CASE("A file that cannot be written is an error", "[xsts][driver]") {
  const scratch_directory scratch;
  std::ofstream(scratch.file("blocked")) << "a file, not a directory";
  const auto file = scratch.file("blocked/mini.txt");
  auto options = mini_options(file);
  options.write_expectations = true;
  const auto outcome = run(options);
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report == "xb_xsts: cannot write " + file.string() + "\n");
}

TEST_CASE("A contributor without a test set is an error", "[xsts][driver]") {
  for (const auto* contributor : {"nobody", "min", "mini/mini.testSet"}) {
    INFO(contributor);
    driver_options options = mini_options(suite / "mini.txt");
    options.contributor = contributor;
    const auto outcome = run(options);
    CHECK(outcome.exit_status == exit_error);
    CHECK(outcome.report ==
          std::string("xb_xsts: suite.xml has no test set of the "
                      "contributor ") +
              contributor + "\n");
  }
}

TEST_CASE("A suite that cannot be read is an error", "[xsts][driver]") {
  driver_options options = mini_options(suite / "mini.txt");
  options.suite = suite / "no-such-directory";
  const auto outcome = run(options);
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report == "xb_xsts: cannot read " +
                              (options.suite / "suite.xml").string() + "\n");
}

TEST_CASE("A bad expectations file is an error with its name",
          "[xsts][driver]") {
  const scratch_directory scratch;
  const auto file = scratch.file("bad.txt");
  std::ofstream(file) << "only-one-field\n";
  const auto outcome = run(mini_options(file));
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report == "xb_xsts: " + file.string() +
                              ": expectations file, line 1: a line must have "
                              "three fields with tabs between\n");
}
