// Behavior of the DOCTYPE reader and of the merge of the external subset
// (doctype.hpp).

#include "doctype.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

  using namespace xb::xmlconf_suite;

} // namespace

TEST_CASE("a document without DOCTYPE has no doctype", "[xmlconf][doctype]") {
  CHECK_FALSE(find_doctype("<doc/>").has_value());
  CHECK_FALSE(find_doctype("").has_value());
}

TEST_CASE("the internal subset is the text between the brackets",
          "[xmlconf][doctype]") {
  const std::string document =
      "<?xml version=\"1.0\"?>\n<!DOCTYPE doc [<!ELEMENT doc EMPTY>]>\n<doc/>";
  const auto found = find_doctype(document);
  REQUIRE(found.has_value());
  CHECK(found->root == "doc");
  CHECK(found->internal_subset == "<!ELEMENT doc EMPTY>");
  CHECK_FALSE(found->system_id.has_value());
  CHECK_FALSE(found->public_id.has_value());
  CHECK(document.substr(found->begin, found->end - found->begin) ==
        "<!DOCTYPE doc [<!ELEMENT doc EMPTY>]>");
}

TEST_CASE("a SYSTEM identifier and a PUBLIC identifier are read",
          "[xmlconf][doctype]") {
  const auto system = find_doctype("<!DOCTYPE doc SYSTEM \"a.dtd\"><doc/>");
  REQUIRE(system.has_value());
  CHECK(system->system_id == "a.dtd");
  CHECK_FALSE(system->public_id.has_value());
  CHECK(system->internal_subset.empty());

  const auto pub =
      find_doctype("<!DOCTYPE doc PUBLIC 'pub id' 'b.dtd' [<!ENTITY e 'x'>]>"
                   "<doc/>");
  REQUIRE(pub.has_value());
  CHECK(pub->public_id == "pub id");
  CHECK(pub->system_id == "b.dtd");
  CHECK(pub->internal_subset == "<!ENTITY e 'x'>");
}

TEST_CASE("quoted strings, comments and instructions of the subset can "
          "contain a bracket and a greater-than sign",
          "[xmlconf][doctype]") {
  const std::string subset =
      "<!ENTITY e \"]>\"><!-- ]> --><?pi ]> ?><!ENTITY f ']'>";
  const auto found = find_doctype("<!DOCTYPE doc [" + subset + "]><doc/>");
  REQUIRE(found.has_value());
  CHECK(found->internal_subset == subset);
}

TEST_CASE("a DOCTYPE in a comment or an instruction before the root is not "
          "the DOCTYPE",
          "[xmlconf][doctype]") {
  const auto found = find_doctype(
      "<!-- <!DOCTYPE a [ --><?x <!DOCTYPE b [ ?><!DOCTYPE doc []><doc/>");
  REQUIRE(found.has_value());
  CHECK(found->root == "doc");
}

TEST_CASE("a document that ends inside the DOCTYPE has no doctype",
          "[xmlconf][doctype]") {
  CHECK_FALSE(find_doctype("<!DOCTYPE doc [<!ELEMENT doc EMPTY>").has_value());
  CHECK_FALSE(find_doctype("<!DOCTYPE doc [<!ENTITY e \"x]>").has_value());
}

TEST_CASE("a document with a UTF-16 byte order mark has no doctype",
          "[xmlconf][doctype]") {
  CHECK_FALSE(
      find_doctype(std::string("\xFF\xFE<\0!\0D\0O\0C\0", 10)).has_value());
}

TEST_CASE("merging puts the internal subset first and the external subset "
          "after it, without a SYSTEM identifier",
          "[xmlconf][doctype]") {
  const std::string document =
      "<?xml version=\"1.0\"?>\n<!DOCTYPE doc SYSTEM \"a.dtd\" "
      "[<!ENTITY e 'in'>]>\n<doc/>";
  const auto found = find_doctype(document);
  REQUIRE(found.has_value());
  const auto merged =
      merge_external_subset(document, *found, "<!ELEMENT doc EMPTY>\n");
  CHECK(merged == "<?xml version=\"1.0\"?>\n<!DOCTYPE doc [<!ENTITY e 'in'>\n"
                  "<!ELEMENT doc EMPTY>\n]>\n<doc/>");
}

TEST_CASE("merging removes the text declaration and the byte order mark of the "
          "external subset",
          "[xmlconf][doctype]") {
  const std::string document = "<!DOCTYPE doc SYSTEM \"a.dtd\"><doc/>";
  const auto found = find_doctype(document);
  REQUIRE(found.has_value());
  const auto merged = merge_external_subset(
      document, *found,
      "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!ELEMENT doc "
      "EMPTY>");
  CHECK(merged == "<!DOCTYPE doc [\n\n<!ELEMENT doc EMPTY>]><doc/>");
}

TEST_CASE("an external subset instruction that only starts with xml is not a "
          "text declaration",
          "[xmlconf][doctype]") {
  const std::string document = "<!DOCTYPE doc SYSTEM \"a.dtd\"><doc/>";
  const auto found = find_doctype(document);
  REQUIRE(found.has_value());
  CHECK(merge_external_subset(document, *found, "<?xml-stylesheet a?>") ==
        "<!DOCTYPE doc [\n<?xml-stylesheet a?>]><doc/>");
}
