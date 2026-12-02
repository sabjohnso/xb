// Behavior of parse_spectest (spectest.hpp) on a small spectest-like file.

#include "spectest.hpp"
#include "suite/file_io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <stdexcept>
#include <string>

#ifndef XB_RELAXNG_TEST_DATA_DIR
#error "XB_RELAXNG_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  using namespace xb::relaxng_suite;
  using xb::suite::read_file;

  const std::filesystem::path data = XB_RELAXNG_TEST_DATA_DIR;

  std::vector<test_case>
  mini() {
    return parse_spectest(read_file(data / "mini-spectest.xml"));
  }

} // namespace

TEST_CASE("one test case for each testCase, in document order",
          "[relaxng][spectest]") {
  const auto cases = mini();
  REQUIRE(cases.size() == 2);
  CHECK(cases[0].number == 1);
  CHECK(cases[1].number == 2);
}

TEST_CASE("an incorrect schema has the text of its element",
          "[relaxng][spectest]") {
  const auto first = mini().at(0);
  CHECK(first.section == "3");
  CHECK_FALSE(first.schema_is_correct);
  CHECK(first.schema == "\n<thisIsJunk/>\n");
  CHECK(first.valid.empty());
  CHECK(first.invalid.empty());
}

TEST_CASE("a correct schema has instance documents and the first section",
          "[relaxng][spectest]") {
  const auto second = mini().at(1);
  CHECK(second.section == "4.5");
  CHECK(second.schema_is_correct);
  CHECK(second.schema ==
        "\n<externalRef xmlns=\"http://relaxng.org/ns/structure/1.0\" "
        "href=\"x\"/>\n");
  REQUIRE(second.valid.size() == 1);
  CHECK(second.valid[0] == "\n<foo/>\n");
  REQUIRE(second.invalid.size() == 2);
  CHECK(second.invalid[0] == "\n<bar/>\n");
}

TEST_CASE("an entity of the internal DTD subset is expanded",
          "[relaxng][spectest]") {
  CHECK(mini().at(1).invalid.at(1) == "\n<foo><b/></foo>\n");
}

TEST_CASE("a resource has its name and the names of its directories",
          "[relaxng][spectest]") {
  const auto resources = mini().at(1).resources;
  REQUIRE(resources.size() == 3);
  CHECK(resources[0].path == "x");
  CHECK(resources[0].text ==
        "\n<element xmlns=\"http://relaxng.org/ns/structure/1.0\" "
        "name=\"foo\">\n  <empty/>\n</element>\n");
  CHECK(resources[1] == resource_file{"sub/y", "\n<text/>\n"});
  CHECK(resources[2] == resource_file{"sub/deep/z", "\n<empty/>\n"});
}

TEST_CASE("the ids are different and name the section and the case",
          "[relaxng][spectest]") {
  const auto second = mini().at(1);
  CHECK(schema_id(mini().at(0)) == "3#case-1/schema");
  CHECK(schema_id(second) == "4.5#case-2/schema");
  CHECK(valid_id(second, 1) == "4.5#case-2/valid-1");
  CHECK(invalid_id(second, 2) == "4.5#case-2/invalid-2");
}

TEST_CASE("a case without a section has an id that is not a comment",
          "[relaxng][spectest]") {
  const auto cases = parse_spectest("<testSuite><testCase><incorrect><x/></"
                                    "incorrect></testCase></testSuite>");
  REQUIRE(cases.size() == 1);
  CHECK(cases[0].section.empty());
  CHECK(schema_id(cases[0]) == "no-section#case-1/schema");
}

TEST_CASE("a text that is not well formed is refused", "[relaxng][spectest]") {
  CHECK_THROWS_AS(parse_spectest("<testSuite><testCase>"), std::runtime_error);
}

TEST_CASE("a testCase without a schema is refused", "[relaxng][spectest]") {
  CHECK_THROWS_AS(parse_spectest("<testSuite><testCase><section>1</section>"
                                 "</testCase></testSuite>"),
                  std::runtime_error);
}
