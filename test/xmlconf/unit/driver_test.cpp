// Behavior of the xb_xmlconf_suite command (driver.hpp) on the mini fixture,
// with a fake processor.

#include "driver.hpp"

#include "catalog.hpp"
#include "expectations.hpp"
#include "fake_processor.hpp"
#include "runner.hpp"
#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"
#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef XB_XMLCONF_TEST_DATA_DIR
#error "XB_XMLCONF_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xmlconf_suite;
  using xb::suite::read_file;
  using xb::xmlconf_suite::testing::fake_processor;

  const fs::path data = XB_XMLCONF_TEST_DATA_DIR;

  class scratch_directory {
  public:
    scratch_directory()
        : path_(fs::temp_directory_path() /
                ("xb_xmlconf_driver_test_" + std::to_string(::getpid()))) {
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

  // Without a manifest both external subsets are unchecked.
  driver_options
  options(const scratch_directory& scratch, const std::string& part,
          bool write) {
    return {data, part, scratch.path() / "expectations.txt", write};
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

} // namespace

TEST_CASE("the arguments round trip", "[xmlconf][driver]") {
  const driver_options o{"suite", "ibm", "e.txt", true, "entities.txt"};
  const auto parsed = parse_arguments(render(o));
  REQUIRE(std::holds_alternative<driver_options>(parsed));
  CHECK(std::get<driver_options>(parsed) == o);
  const driver_options p{"suite", "ibm", "e.txt", false};
  CHECK(std::get<driver_options>(parse_arguments(render(p))) == p);
}

TEST_CASE("the arguments of any options read back as the options, in any "
          "order of the flags",
          "[xmlconf][driver][property]") {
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

TEST_CASE("a missing flag, a missing value and an unknown argument are "
          "messages",
          "[xmlconf][driver]") {
  CHECK(std::holds_alternative<std::string>(parse_arguments({})));
  CHECK(contains(std::get<std::string>(parse_arguments(
                     {"--suite", "a", "--part", "b", "--expectations"})),
                 "--expectations"));
  CHECK(
      contains(std::get<std::string>(parse_arguments({"--bogus"})), "--bogus"));
  CHECK(contains(std::get<std::string>(
                     parse_arguments({"--suite", "a", "--suite", "b", "--part",
                                      "p", "--expectations", "e"})),
                 "two times"));
}

TEST_CASE("the check mode reports the summary and the regressions",
          "[xmlconf][driver]") {
  scratch_directory scratch;
  fake_processor proc;
  const auto outcome = run_driver(options(scratch, "alpha", false), proc);
  CHECK(outcome.exit_status == exit_differences);
  CHECK(contains(outcome.report, "part: alpha\n"));
  CHECK(
      contains(outcome.report,
               "selected: not-wf 1, valid 9, invalid 1, error 1 (not run)\n"));
  CHECK(contains(outcome.report,
                 "valid: 6 as expected, 1 not as expected, 2 not checked\n"));
  // The fake processor accepts the document that is not namespace-well-formed.
  CHECK(contains(outcome.report,
                 "regression: a-no-namespace: expected invalid, got valid: xb "
                 "accepted the document\n"));
}

TEST_CASE("the write mode writes the expectations, then the check mode "
          "matches",
          "[xmlconf][driver]") {
  scratch_directory scratch;
  fake_processor proc;
  const auto written = run_driver(options(scratch, "alpha", true), proc);
  CHECK(written.exit_status == exit_match);
  const auto entries =
      parse_expectations(read_file(scratch.path() / "expectations.txt"));
  REQUIRE(entries.size() == 3);
  CHECK(entries.count("a-no-namespace") == 1);
  // A new entry has the first line of the detail as its reason.
  CHECK(entries.at("a-no-namespace").reason ==
        "untriaged: xb accepted the document");
  const auto checked = run_driver(options(scratch, "alpha", false), proc);
  CHECK(checked.exit_status == exit_match);
  CHECK(contains(checked.report, "known failures: 3\n"));
}

namespace {

  // A processor whose verdicts come from a table: the verdict for a text is
  // the entry of the hash of the text.
  class table_processor final : public processor {
  public:
    explicit table_processor(std::vector<verdict> table)
        : table_(std::move(table)) {}

    check_outcome
    check_well_formed(const input& source) const override {
      const auto& document = source.text;
      return pick(document);
    }

    check_outcome
    validate(const std::string& dtd, const input& source) const override {
      const auto& document = source.text;
      return pick(dtd + '\n' + document);
    }

  private:
    check_outcome
    pick(const std::string& text) const {
      const auto v = table_[std::hash<std::string>{}(text) % table_.size()];
      return {v, v == verdict::valid
                     ? std::string()
                     : "table says " + std::string(xb::suite::to_string(v))};
    }

    std::vector<verdict> table_;
  };

} // namespace

TEST_CASE("for any verdicts, write then check matches, each failure is one "
          "entry, and a second write gives the same file",
          "[xmlconf][driver][property]") {
  CHECK(rc::check([] {
    const auto table =
        *rc::gen::nonEmpty(rc::gen::container<std::vector<verdict>>(
            xb::suite::testing::gen_verdict()));
    const xb::suite::testing::scratch_directory scratch;
    const table_processor proc(table);
    const auto path = scratch.path() / "expectations.txt";
    const driver_options write{data, "alpha", path, true};
    auto check = write;
    check.write_expectations = false;

    RC_ASSERT(run_driver(write, proc).exit_status == exit_match);
    const auto text = read_file(path);
    RC_ASSERT(run_driver(check, proc).exit_status == exit_match);

    std::vector<conformance_test> selected;
    for (const auto& t : read_catalog(data / "xmlconf.xml"))
      if (t.part == "alpha" && is_selected(t)) selected.push_back(t);
    const auto results = run_tests(selected, proc);
    const auto failures = static_cast<std::size_t>(
        std::count_if(results.begin(), results.end(),
                      [](const auto& r) { return !r.passed(); }));
    RC_ASSERT(parse_expectations(text).size() == failures);

    RC_ASSERT(run_driver(write, proc).exit_status == exit_match);
    RC_ASSERT(read_file(path) == text);
  }));
}

TEST_CASE("a part without selected tests is an error", "[xmlconf][driver]") {
  scratch_directory scratch;
  fake_processor proc;
  const auto outcome = run_driver(options(scratch, "gamma", false), proc);
  CHECK(outcome.exit_status == exit_error);
  CHECK(contains(outcome.report, "gamma"));
}

TEST_CASE("a suite without catalog is an error", "[xmlconf][driver]") {
  scratch_directory scratch;
  fake_processor proc;
  driver_options o = options(scratch, "alpha", false);
  o.suite = scratch.path();
  const auto outcome = run_driver(o, proc);
  CHECK(outcome.exit_status == exit_error);
  CHECK(contains(outcome.report, "xmlconf.xml"));
}

TEST_CASE(
    "manifest entries cannot escape the suite through symlinks or traversal") {
  scratch_directory scratch;
  const auto& root = scratch.path();
  xb::suite::write_file(root / "other", "not a fixture");
  xb::suite::write_file(root / "suite/list", "alias\n");
  fs::create_symlink(root / "other", root / "suite/alias");
  const fixtures allowed(root / "suite", root / "suite/list");
  CHECK_THROWS(allowed.load(root / "suite/doc.xml", "alias"));
  xb::suite::write_file(root / "suite/list", "../other\n");
  CHECK_THROWS(fixtures(root / "suite", root / "suite/list"));
}

TEST_CASE("a catalog cannot include an entity outside the suite") {
  scratch_directory scratch;
  const auto& root = scratch.path();
  xb::suite::write_file(root / "outside",
                        "<TEST TYPE='valid' ID='t' URI='foo'/>");
  xb::suite::write_file(root / "suite/xmlconf.xml",
                        "<!DOCTYPE TESTSUITE [<!ENTITY x SYSTEM "
                        "'../outside'>]><TESTSUITE>&x;</TESTSUITE>");
  CHECK_THROWS(read_catalog(root / "suite/xmlconf.xml"));
}
