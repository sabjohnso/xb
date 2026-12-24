// Behavior of run_tests (runner.hpp) with a fake processor and the files of
// the mini fixture.

#include "runner.hpp"
#include "xb_processor.hpp"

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

TEST_CASE("a refused or missing resource cannot pass a syntax test") {
  const fixtures allowed(data, data / "manifest.txt");
  for (const auto& resources : {fixtures{}, allowed}) {
    const auto result =
        run_tests({test("n", test_type::not_wf, "missing-dtd.xml")},
                  xb_processor{}, resources)
            .front();
    CHECK(result.actual == verdict::not_checked);
    CHECK_FALSE(result.passed());
  }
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
  run_tests({test("v", test_type::valid, "external.xml")}, proc,
            fixtures(data, data / "manifest.txt"));
  REQUIRE(proc.validate_calls.size() == 1);
  const auto& [dtd, document] = proc.validate_calls[0];
  CHECK(contains(dtd, "<!ELEMENT item (#PCDATA)>"));
  CHECK_FALSE(contains(dtd, "<?xml"));
  CHECK(contains(document, "SYSTEM"));
  CHECK(contains(dtd, "<!ENTITY greeting \"hello\">"));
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

TEST_CASE("a missing external subset cannot fall back to a syntax pass") {
  fake_processor proc;
  const auto results =
      run_tests({test("m", test_type::invalid, "missing-dtd.xml")}, proc,
                fixtures(data, data / "manifest.txt"));
  CHECK(results.front().actual == verdict::not_checked);
  CHECK(proc.validate_calls.empty());
  CHECK(proc.well_formed_calls.empty());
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
  CHECK(results[0].detail == "cannot read the DTD: fake");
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

TEST_CASE("output is independent of validity and resolves against xml:base") {
  const auto results =
      run_tests(read_catalog(data / "output.xml"), xb_processor{});
  REQUIRE(results.size() == 8);
  CHECK_FALSE(results[0].passed());
  CHECK(results[1].passed());
  CHECK(results[1].id == "match#output");
  CHECK(results[2].passed());
  CHECK(results[3].actual == verdict::invalid);
  CHECK(results[5].actual == verdict::not_checked);
  CHECK(results[7].passed());
}

TEST_CASE(
    "external subsets, parameter and general entities use the same manifest") {
  const fixtures allowed(data, data / "manifest.txt");
  const input doc{"<!DOCTYPE doc SYSTEM 'nested.dtd'><doc><item>&greeting; "
                  "&x;</item></doc>",
                  data / "alpha/input.xml", allowed};
  CHECK(xb_processor()
            .compare_output(
                doc, "<doc><item>hello hello &amp; goodbye</item></doc>", false)
            .result == verdict::valid);
  for (const auto& id :
       {"../manifest.txt", "/etc/passwd", "https://example.org/",
        "internal.xml", "no-such-file.dtd", "cycle.dtd"}) {
    CAPTURE(id);
    const input bad{"<!DOCTYPE doc SYSTEM '" + std::string(id) + "'><doc/>",
                    doc.file, allowed};
    const auto outcome = xb_processor().check_well_formed(bad);
    CHECK(outcome.result == verdict::not_checked);
    const std::string_view path(id);
    if (path == "cycle.dtd")
      CHECK(outcome.detail == "external entity cycle");
    else if (path == "no-such-file.dtd")
      CHECK(outcome.detail.starts_with("external resource unavailable"));
    else
      CHECK(outcome.detail.starts_with("external resource disallowed"));
  }
  CHECK_THROWS(allowed.load(doc.file, "text.ent", 3));
  std::string many = "<!DOCTYPE doc [<!ENTITY x SYSTEM 'text.ent'>]><doc>";
  for (int i = 0; i < 257; ++i)
    many += "&x;";
  const auto limit =
      xb_processor().check_well_formed({many + "</doc>", doc.file, allowed});
  CHECK(limit.result == verdict::not_checked);
  CHECK(limit.detail == "external expansion limit");
}

TEST_CASE("Standalone is invalid only when an external declaration affects the "
          "document") {
  const fixtures allowed(data, data / "manifest.txt");
  for (auto standalone : {"yes", "no"}) {
    for (auto xml : {"<r/>", "<r a=' x '/>", "<r a='x'> </r>", "<r a='x'/>"}) {
      auto dtd = allowed.load(data / "alpha/input.xml", "standalone.dtd").text;
      const input doc{"<?xml version='1.0' standalone='" +
                          std::string(standalone) +
                          "'?><!DOCTYPE r SYSTEM 'standalone.dtd'>" + xml,
                      data / "alpha/input.xml", allowed};
      auto result = xb_processor{}.validate(dtd, doc);
      CAPTURE(standalone, xml, result.detail);
      CHECK(result.result == ((std::string_view(standalone) == "yes" &&
                               std::string_view(xml) != "<r a='x'/>")
                                  ? verdict::invalid
                                  : verdict::valid));
    }
  }
}

TEST_CASE("Validation resolves external parameter entities only through the "
          "manifest") {
  const fixtures allowed(data, data / "manifest.txt");
  auto file = data / "alpha/input.xml";
  auto subset = allowed.load(file, "nested.dtd").text;
  const input doc{"<!DOCTYPE doc SYSTEM 'nested.dtd'><doc><item/></doc>", file,
                  allowed};
  CHECK(xb_processor{}.validate(subset, doc).result == verdict::valid);
  CHECK(xb_processor{}.validate(subset, {doc.text, file, {}}).result ==
        verdict::not_checked);
}

TEST_CASE("PE paths are relative to the external subset that declared them") {
  const fixtures allowed(data, data / "manifest.txt");
  auto file = data / "input.xml";
  auto subset = allowed.load(file, "alpha/nested.dtd").text;
  const input doc{"<!DOCTYPE doc SYSTEM 'alpha/nested.dtd'><doc><item/></doc>",
                  file, allowed};
  auto result = xb_processor{}.validate(subset, doc);
  INFO(result.detail);
  CHECK(result.result == verdict::valid);
}
