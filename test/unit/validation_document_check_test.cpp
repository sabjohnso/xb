// Tests for check_document and format_error_line of xb::validation.

#include <xb/dtd_parser.hpp>
#include <xb/dtd_translator.hpp>
#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validator.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using namespace xb::validation;

namespace {

  const std::string schema_xml = R"(<?xml version="1.0"?>
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="list">
    <xs:complexType>
      <xs:sequence>
        <xs:element name="n" type="xs:int" maxOccurs="unbounded"/>
      </xs:sequence>
    </xs:complexType>
  </xs:element>
</xs:schema>)";

  grammar
  make_grammar() {
    xb::expat_reader reader(schema_xml);
    xb::schema_parser parser;
    xb::schema_set set;
    set.add(parser.parse(reader));
    set.resolve();
    return grammar::compile(set);
  }

  const grammar&
  shared_grammar() {
    static const grammar g = make_grammar();
    return g;
  }

  std::string
  list_of(const std::vector<std::string>& values) {
    std::string xml = "<list>\n";
    for (const auto& v : values)
      xml += "<n>" + v + "</n>\n";
    return xml + "</list>";
  }

  std::vector<validation_error>
  reference_errors(const std::string& xml) {
    xb::expat_reader reader(xml);
    collect_errors sink;
    validate(reader, shared_grammar(), sink);
    return sink.errors();
  }

} // namespace

TEST_CASE("check_document: a valid document has no errors",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"1", "2"}));
  CHECK(r.outcome == document_outcome::valid);
  CHECK(r.errors.empty());
}

TEST_CASE("check_document: an invalid document gives its errors",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"1", "x"}));
  REQUIRE(r.outcome == document_outcome::invalid);
  REQUIRE(r.errors.size() == 1);
  CHECK(r.errors[0].line == 3);
}

TEST_CASE("check_document: a document that is not well-formed",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), "<list><n>1</list>");
  CHECK(r.outcome == document_outcome::not_well_formed);
  CHECK(!r.failure.empty());
  CHECK(r.errors.empty());
}

TEST_CASE("check_document: an empty text is not well-formed",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), "");
  CHECK(r.outcome == document_outcome::not_well_formed);
}

TEST_CASE("check_document: a limit of one keeps the first error only",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"x", "y", "z"}), 1);
  REQUIRE(r.outcome == document_outcome::invalid);
  REQUIRE(r.errors.size() == 1);
  CHECK(r.errors[0] == reference_errors(list_of({"x", "y", "z"}))[0]);
}

TEST_CASE("check_document: a limit above the error count changes nothing",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"x", "y"}), 10);
  CHECK(r.errors.size() == 2);
}

TEST_CASE("check_document: a limit of zero keeps no error but the document "
          "is invalid",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"x"}), 0);
  CHECK(r.errors.empty());
  CHECK(r.outcome == document_outcome::invalid);
}

TEST_CASE("check_document: a limit of zero keeps a valid document valid",
          "[validation][document_check]") {
  auto r = check_document(shared_grammar(), list_of({"7"}), 0);
  CHECK(r.outcome == document_outcome::valid);
}

TEST_CASE("check_document: the default limit is finite",
          "[validation][document_check]") {
  CHECK(default_max_errors == 100);
  const std::vector<std::string> bad(default_max_errors + 50, "x");
  const auto xml = list_of(bad);
  const auto by_default = check_document(shared_grammar(), xml);
  REQUIRE(by_default.outcome == document_outcome::invalid);
  CHECK(by_default.errors.size() == default_max_errors);
  CHECK(by_default.errors ==
        check_document(shared_grammar(), xml, default_max_errors).errors);
}

TEST_CASE("check_document: std::nullopt asks for no limit",
          "[validation][document_check]") {
  const std::vector<std::string> bad(default_max_errors + 50, "x");
  const auto all = check_document(shared_grammar(), list_of(bad), std::nullopt);
  CHECK(all.errors.size() == default_max_errors + 50);
}

TEST_CASE("check_document: a deep document with errors stays small",
          "[validation][document_check]") {
  // Nested elements, each with an error: the default limit stops the
  // validation after 100 errors, and a path is short.  The depth stays below
  // the depth limit of expat_reader (expat_reader_options::max_depth), which
  // refuses a deeper document before the validator sees it.
  const std::size_t depth = xb::expat_reader_options{}.max_depth - 1;
  const std::string deep_schema = R"(<?xml version="1.0"?>
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="a">
    <xs:complexType>
      <xs:sequence><xs:element ref="a" minOccurs="0"/></xs:sequence>
      <xs:attribute name="x" use="required"/>
    </xs:complexType>
  </xs:element>
</xs:schema>)";
  xb::expat_reader reader(deep_schema);
  xb::schema_parser parser;
  xb::schema_set set;
  set.add(parser.parse(reader));
  set.resolve();
  const auto g = grammar::compile(set);
  std::string xml;
  for (std::size_t i = 0; i < depth; ++i)
    xml += "<a>";
  for (std::size_t i = 0; i < depth; ++i)
    xml += "</a>";
  const auto result = check_document(g, xml);
  CHECK(result.errors.size() == default_max_errors);
  const auto longest =
      std::max_element(result.errors.begin(), result.errors.end(),
                       [](const auto& l, const auto& r) {
                         return l.path.size() < r.path.size();
                       });
  REQUIRE(longest != result.errors.end());
  CHECK(longest->path.size() < 200);
  const auto unlimited = check_document(g, xml, std::nullopt);
  CHECK(unlimited.errors.size() == depth);
  CHECK(std::all_of(unlimited.errors.begin(), unlimited.errors.end(),
                    [](const auto& e) { return e.path.size() < 200; }));
}

TEST_CASE("check_document: errors equal the errors of validate",
          "[validation][document_check]") {
  CHECK(rc::check(
      "same errors as validate, and a limit gives a prefix",
      [](const std::vector<bool>& good, std::size_t limit) {
        std::vector<std::string> values;
        for (bool b : good)
          values.push_back(b ? "7" : "bad");
        const auto xml = list_of(values);
        const auto expected = reference_errors(xml);

        const auto all = check_document(shared_grammar(), xml, std::nullopt);
        RC_ASSERT(all.errors == expected);

        const std::size_t n = limit % 5;
        const auto cut = check_document(shared_grammar(), xml, n);
        RC_ASSERT((cut.outcome == document_outcome::invalid) ==
                  !expected.empty());
        const std::size_t keep = std::min(n, expected.size());
        RC_ASSERT(cut.errors == std::vector<validation_error>(
                                    expected.begin(), expected.begin() + keep));
      }));
}

// validation_error::column is 0-based, as xml_reader::column() gives it.  The
// line shows it 1-based, as compilers and editors count columns.
TEST_CASE("format_error_line: the format of one line",
          "[validation][document_check]") {
  validation_error e{3, 4, "/list/n[2]", "The value is not an int."};
  CHECK(format_error_line("a.xml", e) ==
        "a.xml:3:5: /list/n[2]: The value is not an int.");
}

TEST_CASE("format_error_line: the column of the line is the 0-based column "
          "plus 1",
          "[validation][document_check]") {
  CHECK(rc::check("1-based column", [](std::size_t line, std::size_t column) {
    RC_PRE(column < std::numeric_limits<std::size_t>::max());
    const auto text =
        format_error_line("d", validation_error{line, column, "/p", "m"});
    RC_ASSERT(text == "d:" + std::to_string(line) + ':' +
                          std::to_string(column + 1) + ": /p: m");
  }));
}

// Characterization: expat gives no position for an attribute, so an error for
// an attribute has the position of the start tag of its element.
TEST_CASE("check_document: an attribute error has the position of its element",
          "[validation][document_check]") {
  const auto result =
      check_document(shared_grammar(), "<list>\n  <n x=\"1\">5</n>\n</list>");
  REQUIRE(result.outcome == document_outcome::invalid);
  REQUIRE(result.errors.size() == 1);
  const auto& error = result.errors[0];
  CHECK(error.path.find("@x") != std::string::npos);
  CHECK(error.line == 2);
  CHECK(error.column == 2);
}

TEST_CASE("format_error_line: a line break becomes a space",
          "[validation][document_check]") {
  validation_error e{1, 0, "/a\n/b", "one\r\ntwo\tthree"};
  CHECK(format_error_line("d", e) == "d:1:1: /a /b: one  two three");
}

TEST_CASE("format_error_line: never holds a line break",
          "[validation][document_check]") {
  CHECK(rc::check(
      "one line", [](const std::string& path, const std::string& message) {
        const auto line =
            format_error_line("doc.xml", validation_error{1, 2, path, message});
        RC_ASSERT(line.find('\n') == std::string::npos);
        RC_ASSERT(line.find('\r') == std::string::npos);
        RC_ASSERT(line.size() == std::string("doc.xml:1:3: ").size() +
                                     path.size() + 2 + message.size());
      }));
}

TEST_CASE(
    "DTD document checks preserve lexical constraints without changing XSD") {
  auto dtd = grammar::compile(xb::dtd_translate(
      xb::dtd_parser{}.parse("<!ELEMENT r (a*)><!ELEMENT a EMPTY><!ATTLIST a "
                             "xml:space (preserve|default) #IMPLIED>")));
  for (auto xml :
       {"<r><a><!--comment--></a></r>", "<r><a><?pi?></a></r>", "<r>&#32;</r>",
        "<!DOCTYPE a><r/>", "<r><![CDATA[ ]]></r>"}) {
    CAPTURE(xml);
    CHECK(check_document(dtd, xml).outcome == document_outcome::invalid);
    auto limited = check_document(dtd, xml, 0);
    CHECK(limited.outcome == document_outcome::invalid);
    CHECK(limited.errors.empty());
  }
  CHECK(check_document(dtd, "<r> <a xml:space='preserve'/></r>").outcome ==
        document_outcome::valid);
  CHECK(check_document(dtd, "<r><a><!--comment--></a>").outcome ==
        document_outcome::not_well_formed);
  CHECK(check_document(make_grammar(), "<list>&#32;<n>1</n></list>").outcome ==
        document_outcome::valid);
}

TEST_CASE(
    "DTD lexical errors identify the offending line and undeclared children") {
  auto dtd = grammar::compile(xb::dtd_translate(
      xb::dtd_parser{}.parse("<!ELEMENT r (a|missing)*><!ELEMENT a EMPTY>")));
  auto result = check_document(dtd, "<r>\n<a><!--comment--></a></r>");
  REQUIRE(result.errors.size() == 1);
  CHECK(result.errors.front().line == 2);
  CHECK(check_document(dtd, "<r><missing/></r>").outcome ==
        document_outcome::invalid);
  CHECK(check_document(dtd, "<r><a/></r>").outcome == document_outcome::valid);
}

TEST_CASE("DTD ENTITY defaults apply only when used and IDREFS resolve at end "
          "of input") {
  auto dtd = grammar::compile(xb::dtd_translate(xb::dtd_parser{}.parse(
      "<!ELEMENT r ANY><!NOTATION n SYSTEM 'n'><!ENTITY x SYSTEM 'x' NDATA n>"
      "<!ATTLIST r e ENTITY 'missing' refs IDREFS #IMPLIED id ID #IMPLIED>")));
  CHECK(check_document(dtd, "<r/>").outcome == document_outcome::invalid);
  CHECK(
      check_document(dtd, "<r e='x' refs='a'><r e='x' id='a'/></r>").outcome ==
      document_outcome::valid);
  CHECK(check_document(dtd, "<r e='x' refs='a b'><r e='x' id='a'/></r>")
            .outcome == document_outcome::invalid);
}
