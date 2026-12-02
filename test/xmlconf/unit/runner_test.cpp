// Behavior of run_tests (runner.hpp) with a fake processor and the files of
// the mini fixture.

#include "runner.hpp"

#include "fake_processor.hpp"
#include "suite/file_io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#ifndef XB_XMLCONF_TEST_DATA_DIR
#error "XB_XMLCONF_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xmlconf_suite;
  using xb::xmlconf_suite::testing::fake_processor;

  const fs::path data = XB_XMLCONF_TEST_DATA_DIR;

  conformance_test
  test(std::string id, test_type type, const std::string& file) {
    conformance_test t;
    t.id = std::move(id);
    t.type = type;
    t.document = data / "alpha" / file;
    t.part = "alpha";
    return t;
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

} // namespace

TEST_CASE("a not-wf test expects a refusal of the document",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("n", test_type::not_wf, "notwf.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].id == "n");
  CHECK(results[0].type == test_type::not_wf);
  CHECK(results[0].expected == verdict::invalid);
  CHECK(results[0].actual == verdict::invalid);
  CHECK(results[0].detail == "fake refusal");
  CHECK(results[0].passed());
  REQUIRE(proc.well_formed_calls.size() == 1);
  CHECK(proc.well_formed_calls[0] == "<doc>\n");
  CHECK(proc.validate_calls.empty());
}

TEST_CASE("a not-wf document with an external subset is checked with the "
          "subset merged into it",
          "[xmlconf][runner]") {
  fake_processor proc;
  run_tests({test("n", test_type::not_wf, "external.xml")}, proc);
  REQUIRE(proc.well_formed_calls.size() == 1);
  CHECK(contains(proc.well_formed_calls[0], "<!DOCTYPE doc [\n"));
  CHECK(contains(proc.well_formed_calls[0], "<!ENTITY greeting \"hello\">"));
  CHECK_FALSE(contains(proc.well_formed_calls[0], "SYSTEM"));
}

TEST_CASE("a not-wf document whose external subset is missing is checked "
          "as it is",
          "[xmlconf][runner]") {
  fake_processor proc;
  run_tests({test("n", test_type::not_wf, "missing-dtd.xml")}, proc);
  REQUIRE(proc.well_formed_calls.size() == 1);
  CHECK(contains(proc.well_formed_calls[0], "SYSTEM \"no-such-file.dtd\""));
}

TEST_CASE("a valid test passes the internal subset as the DTD",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("v", test_type::valid, "internal.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].actual == verdict::valid);
  CHECK(results[0].passed());
  REQUIRE(proc.validate_calls.size() == 1);
  const auto& [dtd, document] = proc.validate_calls[0];
  CHECK(contains(dtd, "<!ELEMENT doc (item+)>"));
  CHECK(contains(dtd, "<!ENTITY greeting \"hello\">"));
  CHECK_FALSE(contains(dtd, "<!DOCTYPE"));
  CHECK(contains(document, "<doc><item>&greeting;</item></doc>"));
}

TEST_CASE("an invalid test expects the verdict invalid", "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("i", test_type::invalid, "invalid.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].expected == verdict::invalid);
  CHECK(results[0].actual == verdict::invalid);
  CHECK(results[0].detail == "fake error");
}

TEST_CASE("a document that xb accepts, for a test that expects invalid, has "
          "a detail",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("i", test_type::invalid, "internal.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].actual == verdict::valid);
  CHECK_FALSE(results[0].passed());
  CHECK(results[0].detail == "xb accepted the document");
}

TEST_CASE("the DTD of a document with an external subset is the internal "
          "subset followed by the external subset, without text declaration",
          "[xmlconf][runner]") {
  fake_processor proc;
  run_tests({test("v", test_type::valid, "external.xml")}, proc);
  REQUIRE(proc.validate_calls.size() == 1);
  const auto& [dtd, document] = proc.validate_calls[0];
  CHECK(contains(dtd, "<!ELEMENT item (#PCDATA)>"));
  CHECK_FALSE(contains(dtd, "<?xml"));
  CHECK(contains(document, "<!DOCTYPE doc ["));
  CHECK(contains(document, "<!ENTITY greeting \"hello\">"));
  CHECK_FALSE(contains(document, "SYSTEM"));
}

TEST_CASE("a document without DOCTYPE gets the well-formedness check, and "
          "xb reads it as it should",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("d", test_type::valid, "nodoctype.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].actual == verdict::valid);
  CHECK(results[0].passed());
  CHECK(proc.validate_calls.empty());
  CHECK(proc.well_formed_calls.size() == 1);
}

TEST_CASE("a document without DOCTYPE that xb refuses fails, with the reason "
          "that the validity could not be checked",
          "[xmlconf][runner]") {
  fake_processor proc;
  for (const auto type : {test_type::valid, test_type::invalid}) {
    const auto results =
        run_tests({test("d", type, "nodoctype-notwf.xml")}, proc);
    REQUIRE(results.size() == 1);
    // The suite documents of a validity test are well-formed.
    CHECK(results[0].expected == verdict::valid);
    CHECK(results[0].actual == verdict::invalid);
    CHECK(results[0].detail ==
          "the document has no DOCTYPE; well-formedness check: fake refusal");
  }
}

TEST_CASE("a missing external subset gets the well-formedness check",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("m", test_type::invalid, "missing-dtd.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].actual == verdict::valid);
  CHECK(proc.validate_calls.empty());
  CHECK(proc.well_formed_calls.size() == 1);
}

TEST_CASE("the well-formedness check of a missing external subset gets the "
          "original document",
          "[xmlconf][runner]") {
  fake_processor proc;
  run_tests({test("m", test_type::valid, "missing-dtd.xml")}, proc);
  REQUIRE(proc.well_formed_calls.size() == 1);
  CHECK(proc.well_formed_calls[0] ==
        xb::suite::read_file(data / "alpha" / "missing-dtd.xml"));
  run_tests({test("d", test_type::valid, "nodoctype.xml")}, proc);
  REQUIRE(proc.well_formed_calls.size() == 2);
  CHECK(proc.well_formed_calls[1] ==
        xb::suite::read_file(data / "alpha" / "nodoctype.xml"));
}

TEST_CASE("a valid test with NAMESPACE=\"yes\" is validated, and not "
          "refused",
          "[xmlconf][runner]") {
  fake_processor proc;
  auto checked = test("y", test_type::valid, "internal.xml");
  checked.namespaces = "yes";
  const auto results = run_tests({checked}, proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].actual == verdict::valid);
  CHECK(results[0].passed());
  CHECK(proc.validate_calls.size() == 1);
  CHECK(proc.well_formed_calls.empty());
}

TEST_CASE("a DTD that xb cannot read gets the well-formedness check of the "
          "document",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results =
      run_tests({test("u", test_type::valid, "unreadable-dtd.xml")}, proc);
  REQUIRE(results.size() == 1);
  CHECK(proc.validate_calls.size() == 1);
  CHECK(proc.well_formed_calls.size() == 1);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].actual == verdict::valid);
  CHECK(results[0].passed());
}

TEST_CASE("a valid test of a document that is not namespace-well-formed "
          "expects the refusal",
          "[xmlconf][runner]") {
  fake_processor proc;
  auto refused = test("r", test_type::valid, "notwf.xml");
  refused.namespaces = "no";
  auto accepted = test("a", test_type::valid, "internal.xml");
  accepted.namespaces = "no";
  const auto results = run_tests({refused, accepted}, proc);
  REQUIRE(results.size() == 2);
  CHECK(results[0].expected == verdict::invalid);
  CHECK(results[0].actual == verdict::invalid);
  CHECK(results[0].passed());
  CHECK(results[1].expected == verdict::invalid);
  CHECK(results[1].actual == verdict::valid);
  CHECK(results[1].detail == "xb accepted the document");
  CHECK(proc.validate_calls.empty());
  CHECK(proc.well_formed_calls.size() == 2);
}

TEST_CASE("a document that cannot be read is not checked",
          "[xmlconf][runner]") {
  fake_processor proc;
  const auto results = run_tests({test("x", test_type::valid, "no-such.xml"),
                                  test("y", test_type::not_wf, "no-such.xml")},
                                 proc);
  REQUIRE(results.size() == 2);
  CHECK(results[0].actual == verdict::not_checked);
  CHECK(contains(results[0].detail, "cannot read"));
  CHECK(results[1].actual == verdict::not_checked);
}

TEST_CASE("an error test has no result", "[xmlconf][runner]") {
  fake_processor proc;
  const auto results = run_tests({test("e", test_type::error, "notwf.xml"),
                                  test("v", test_type::valid, "internal.xml")},
                                 proc);
  REQUIRE(results.size() == 1);
  CHECK(results[0].id == "v");
}

TEST_CASE("the results are in the order of the tests", "[xmlconf][runner]") {
  fake_processor proc;
  const auto results = run_tests({test("c", test_type::valid, "internal.xml"),
                                  test("a", test_type::not_wf, "notwf.xml"),
                                  test("b", test_type::invalid, "invalid.xml")},
                                 proc);
  REQUIRE(results.size() == 3);
  CHECK(results[0].id == "c");
  CHECK(results[1].id == "a");
  CHECK(results[2].id == "b");
}
