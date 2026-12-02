// Behavior of the catalog reader and of the selection (catalog.hpp), on the
// mini fixture in unit/data.

#include "catalog.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef XB_XMLCONF_TEST_DATA_DIR
#error "XB_XMLCONF_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xmlconf_suite;

  const fs::path data = XB_XMLCONF_TEST_DATA_DIR;

  const conformance_test&
  find(const std::vector<conformance_test>& tests, const std::string& id) {
    const auto at =
        std::find_if(tests.begin(), tests.end(),
                     [&](const conformance_test& t) { return t.id == id; });
    if (at == tests.end()) throw std::runtime_error("no test " + id);
    return *at;
  }

  std::vector<std::string>
  ids(const std::vector<conformance_test>& tests) {
    std::vector<std::string> out;
    for (const auto& t : tests)
      out.push_back(t.id);
    return out;
  }

} // namespace

TEST_CASE("the catalog reader reads the tests of an external entity, in order",
          "[xmlconf][catalog]") {
  const auto tests = read_catalog(data / "xmlconf.xml");
  CHECK(ids(tests) == std::vector<std::string>{
                          "a-notwf", "a-internal", "a-invalid", "a-external",
                          "a-nodoctype", "a-missing-dtd", "a-error", "a-xml11",
                          "a-old-edition", "a-new-edition", "a-no-namespace",
                          "a-namespace-spec", "a-ns-errata", "a-ns11",
                          "a-version11", "a-version-both", "b-1"});
}

TEST_CASE("the catalog reader gives the type, the file and the part",
          "[xmlconf][catalog]") {
  const auto tests = read_catalog(data / "xmlconf.xml");
  CHECK(find(tests, "a-notwf").type == test_type::not_wf);
  CHECK(find(tests, "a-internal").type == test_type::valid);
  CHECK(find(tests, "a-invalid").type == test_type::invalid);
  CHECK(find(tests, "a-error").type == test_type::error);
  CHECK(find(tests, "a-internal").document == data / "alpha" / "internal.xml");
  CHECK(find(tests, "b-1").document == data / "beta" / "b1.xml");
  CHECK(find(tests, "a-internal").part == "alpha");
  CHECK(find(tests, "b-1").part == "beta");
}

TEST_CASE("the catalog reader gives the optional attributes",
          "[xmlconf][catalog]") {
  const auto tests = read_catalog(data / "xmlconf.xml");
  CHECK(find(tests, "a-xml11").recommendation == "XML1.1");
  CHECK(find(tests, "a-xml11").version == "1.1");
  CHECK(find(tests, "a-old-edition").edition == "1 2 3 4");
  CHECK(find(tests, "a-no-namespace").namespaces == "no");
  CHECK(find(tests, "a-internal").recommendation.empty());
}

TEST_CASE("the catalog reader refuses a file that it cannot read",
          "[xmlconf][catalog]") {
  CHECK_THROWS_AS(read_catalog(data / "no-such-catalog.xml"),
                  std::runtime_error);
}

TEST_CASE("the selection keeps the tests for XML 1.0, edition 5, and the "
          "tests of Namespaces in XML 1.0",
          "[xmlconf][catalog]") {
  const auto selected = select_tests(read_catalog(data / "xmlconf.xml"));
  CHECK(ids(selected) ==
        std::vector<std::string>{
            "a-notwf", "a-internal", "a-invalid", "a-external", "a-nodoctype",
            "a-missing-dtd", "a-error", "a-new-edition", "a-no-namespace",
            "a-namespace-spec", "a-ns-errata", "a-version-both", "b-1"});
}

TEST_CASE("each reason to leave a test out of the selection has a test",
          "[xmlconf][catalog]") {
  const auto tests = read_catalog(data / "xmlconf.xml");
  // XML 1.1 (the recommendation, and the version alone).
  CHECK_FALSE(is_selected(find(tests, "a-xml11")));
  CHECK_FALSE(is_selected(find(tests, "a-version11")));
  // An edition list without 5.
  CHECK_FALSE(is_selected(find(tests, "a-old-edition")));
  // Namespaces in XML 1.1.
  CHECK_FALSE(is_selected(find(tests, "a-ns11")));
  // Kept: a version list with 1.0, edition 5, the two editions of
  // Namespaces in XML 1.0, and a document that is not namespace-well-formed
  // (the runner expects its refusal).
  CHECK(is_selected(find(tests, "a-version-both")));
  CHECK(is_selected(find(tests, "a-new-edition")));
  CHECK(is_selected(find(tests, "a-namespace-spec")));
  CHECK(is_selected(find(tests, "a-ns-errata")));
  CHECK(is_selected(find(tests, "a-no-namespace")));
}

TEST_CASE("the test types have a name", "[xmlconf][catalog]") {
  CHECK(to_string(test_type::not_wf) == "not-wf");
  CHECK(to_string(test_type::valid) == "valid");
  CHECK(to_string(test_type::invalid) == "invalid");
  CHECK(to_string(test_type::error) == "error");
}
