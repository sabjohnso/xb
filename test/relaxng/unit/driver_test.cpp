// Behavior of the xb_relaxng_suite command (driver.hpp) on the mini fixture,
// with a fake processor.

#include "driver.hpp"

#include "expectations.hpp"
#include "fake_processor.hpp"
#include "runner.hpp"
#include "spectest.hpp"
#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"
#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef XB_RELAXNG_TEST_DATA_DIR
#error "XB_RELAXNG_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::relaxng_suite;
  using xb::relaxng_suite::testing::fake_processor;
  using xb::suite::read_file;
  using xb::suite::write_file;

  const fs::path data = XB_RELAXNG_TEST_DATA_DIR;

  class scratch_directory {
  public:
    scratch_directory()
        : path_(fs::temp_directory_path() /
                ("xb_relaxng_driver_test_" + std::to_string(::getpid()))) {
      fs::create_directories(path_);
    }

    ~scratch_directory() {
      std::error_code ignored;
      fs::remove_all(path_, ignored);
    }

    const fs::path&
    path() const {
      return path_;
    }

  private:
    fs::path path_;
  };

  // The fake processor loads a schema file that contains "ok".  The schemas
  // of the fixture are "<thisIsJunk/>" and an externalRef: only the junk
  // text has no "ok", and "good" is in no document.  Thus the incorrect
  // schema passes, the correct schema does not load (no "ok"), and its three
  // documents are not checked.
  driver_options
  options(const scratch_directory& scratch, bool write) {
    return {data / "mini-spectest.xml", scratch.path() / "expectations.txt",
            scratch.path() / "work", write};
  }

} // namespace

TEST_CASE("the compact syntax run takes the correct schemas only, and has "
          "its own header",
          "[relaxng][driver]") {
  scratch_directory scratch;
  const auto plain = run_driver(options(scratch, false), fake_processor());
  const auto outcome = run_driver(options(scratch, false), fake_processor(),
                                  run_variant::compact_syntax);
  // The fixture has one incorrect schema and one correct schema.
  CHECK(plain.report.find("test cases: 2") != std::string::npos);
  CHECK(outcome.report.find("test cases: 1") != std::string::npos);
  CHECK(outcome.report.find("incorrect schemas: 0 refused, 0 not refused, "
                            "0 not checked") != std::string::npos);
  CHECK(outcome.report.find("regression: 3#case-1") == std::string::npos);
  CHECK(outcome.report.find("regression: 4.5#case-2/schema") !=
        std::string::npos);

  auto write = options(scratch, true);
  REQUIRE(run_driver(write, fake_processor(), run_variant::compact_syntax)
              .exit_status == exit_match);
  const auto text = read_file(write.expectations);
  CHECK(text.rfind(
            std::string(expectations_header_of(run_variant::compact_syntax)),
            0) == 0U);
  CHECK(expectations_header_of(run_variant::compact_syntax) !=
        expectations_header_of(run_variant::xml));
  CHECK(text.find("RNC") != std::string::npos);
}

TEST_CASE("the arguments round trip", "[relaxng][driver]") {
  const driver_options o{"s.xml", "e.txt", "w", true};
  const auto parsed = parse_arguments(render(o));
  REQUIRE(std::holds_alternative<driver_options>(parsed));
  CHECK(std::get<driver_options>(parsed) == o);
  const driver_options p{"s.xml", "e.txt", "w", false};
  CHECK(std::get<driver_options>(parse_arguments(render(p))) == p);
}

TEST_CASE("the arguments of any options read back as the options, in any "
          "order of the flags",
          "[relaxng][driver][property]") {
  using xb::suite::testing::gen_flag_value;
  using xb::suite::testing::shuffled_flags;
  CHECK(rc::check([] {
    const driver_options o{*gen_flag_value(), *gen_flag_value(),
                           *gen_flag_value(), *rc::gen::arbitrary<bool>()};
    for (const auto& arguments : {render(o), shuffled_flags(render(o))}) {
      const auto parsed = parse_arguments(arguments);
      RC_ASSERT(std::holds_alternative<driver_options>(parsed));
      RC_ASSERT(std::get<driver_options>(parsed) == o);
    }
  }));
}

TEST_CASE(
    "a missing flag, a missing value and an unknown argument are messages",
    "[relaxng][driver]") {
  CHECK(std::holds_alternative<std::string>(parse_arguments({})));
  CHECK(std::get<std::string>(
            parse_arguments(
                {"--spectest", "a", "--expectations", "b", "--work-dir"}))
            .find("--work-dir") != std::string::npos);
  CHECK(std::get<std::string>(
            parse_arguments({"--spectest", "a", "--expectations", "b",
                             "--work-dir", "c", "--bogus"}))
            .find("--bogus") != std::string::npos);
  CHECK(usage().find("--write-expectations") != std::string::npos);
}

TEST_CASE("without an expectations file the failures are differences",
          "[relaxng][driver]") {
  scratch_directory scratch;
  const auto outcome = run_driver(options(scratch, false), fake_processor());
  CHECK(outcome.exit_status == exit_differences);
  CHECK(outcome.report.find("test cases: 2") != std::string::npos);
  CHECK(outcome.report.find("regression: 4.5#case-2/schema") !=
        std::string::npos);
}

TEST_CASE("the written expectations make the check pass", "[relaxng][driver]") {
  scratch_directory scratch;
  const auto written = run_driver(options(scratch, true), fake_processor());
  CHECK(written.exit_status == exit_match);
  const auto entries =
      parse_expectations(read_file(scratch.path() / "expectations.txt"));
  CHECK(entries.size() == 4);
  const auto checked = run_driver(options(scratch, false), fake_processor());
  CHECK(checked.exit_status == exit_match);
  CHECK(checked.report.find("known failures: 4") != std::string::npos);
}

TEST_CASE("writing again keeps the reasons", "[relaxng][driver]") {
  scratch_directory scratch;
  run_driver(options(scratch, true), fake_processor());
  const auto path = scratch.path() / "expectations.txt";
  auto entries = parse_expectations(read_file(path));
  entries.begin()->second.reason = "unsupported";
  const auto key = entries.begin()->first;
  write_file(path,
             xb::suite::format_expectations(entries, expectations_header));
  run_driver(options(scratch, true), fake_processor());
  CHECK(parse_expectations(read_file(path)).at(key).reason == "unsupported");
}

namespace {

  // A processor whose verdicts come from a table: the verdict of a schema
  // file or of a document is the entry of the hash of its text.  A schema
  // loads exactly when its verdict is valid.
  class table_processor final : public processor {
  public:
    explicit table_processor(std::vector<verdict> table)
        : table_(std::move(table)) {}

    load_outcome
    load(const fs::path& schema_file, const resource_map&) const override {
      load_outcome out;
      out.outcome = pick(read_file(schema_file));
      if (out.outcome.result == verdict::valid)
        out.schema = std::make_unique<schema>(table_);
      return out;
    }

  private:
    check_outcome
    pick(const std::string& text) const {
      const auto v = table_[std::hash<std::string>{}(text) % table_.size()];
      return {v, v == verdict::valid
                     ? std::string()
                     : "table says " + std::string(xb::suite::to_string(v))};
    }

    class schema final : public loaded_schema {
    public:
      explicit schema(std::vector<verdict> table) : table_(std::move(table)) {}

      check_outcome
      check(const std::string& document) const override {
        const auto v =
            table_[std::hash<std::string>{}(document) % table_.size()];
        return {v, v == verdict::valid
                       ? std::string()
                       : "table says " + std::string(xb::suite::to_string(v))};
      }

    private:
      std::vector<verdict> table_;
    };

    std::vector<verdict> table_;
  };

} // namespace

TEST_CASE("for any verdicts, write then check matches, each failure is one "
          "entry, and a second write gives the same file",
          "[relaxng][driver][property]") {
  CHECK(rc::check([] {
    const auto table =
        *rc::gen::nonEmpty(rc::gen::container<std::vector<verdict>>(
            xb::suite::testing::gen_verdict()));
    const xb::suite::testing::scratch_directory scratch;
    const table_processor proc(table);
    const auto path = scratch.path() / "expectations.txt";
    const driver_options write{data / "mini-spectest.xml", path,
                               scratch.path() / "work", true};
    auto check = write;
    check.write_expectations = false;

    const auto written = run_driver(write, proc);
    RC_ASSERT(written.exit_status == exit_match);
    const auto text = read_file(path);
    RC_ASSERT(run_driver(check, proc).exit_status == exit_match);

    const auto results = run_cases(parse_spectest(read_file(write.spectest)),
                                   proc, write.work_dir);
    const auto failures = static_cast<std::size_t>(
        std::count_if(results.begin(), results.end(),
                      [](const auto& r) { return !r.passed(); }));
    RC_ASSERT(parse_expectations(text).size() == failures);

    RC_ASSERT(run_driver(write, proc).exit_status == exit_match);
    RC_ASSERT(read_file(path) == text);
  }));
}

TEST_CASE("an unreadable spectest file is an error", "[relaxng][driver]") {
  scratch_directory scratch;
  auto o = options(scratch, false);
  o.spectest = scratch.path() / "missing.xml";
  const auto outcome = run_driver(o, fake_processor());
  CHECK(outcome.exit_status == exit_error);
  CHECK(outcome.report.find("missing.xml") != std::string::npos);
}
