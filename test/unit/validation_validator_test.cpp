// Tests for xb::validation::validator and validate().
//
// The example tests cover each rule of the phase 3 scope: the root, the
// content kinds, the content models, the attributes, the fixed values, the
// ID tables, the error paths and the recovery after an error.
//
// The property tests use a reference generator.  It builds a purchase
// order document as a member of the schema's language.  The laws:
//   - A member document is valid.
//   - One mutation of a member (a required child removed, a child
//     duplicated, two children swapped, an undeclared attribute or element
//     added, a value changed to a value outside its type, a required
//     attribute removed) gives an error with the path and the message
//     that belong to this mutation.
//   - validate() reports the same errors as a validator behind a
//     validating_reader, whatever the binding function reads.
//   - throw_on_first_error throws the first error of collect_errors.
//   - The grammar is immutable: validating a second document with the same
//     grammar gives the same errors as a fresh grammar.

#include "../../src/lib/validation/counter_table.hpp"
#include "../../src/lib/validation/id_table.hpp"
#include "../../src/lib/validation/path_builder.hpp"
#include "../../src/lib/validation/schema_index.hpp"
#include "../../src/lib/validation/wildcard_witness.hpp"

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validating_reader.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/validation/validator.hpp>
#include <xb/xml_io.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using xb::validation::collect_errors;
using xb::validation::grammar;
using xb::validation::invalid_document;
using xb::validation::throw_on_first_error;
using xb::validation::validate;
using xb::validation::validating_reader;
using xb::validation::validation_error;
using xb::validation::validator;

namespace {

  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=200", /*overwrite=*/0);
    return true;
  }();

  // -- Helpers ------------------------------------------------------------

  std::string
  schema_text(const std::string& body, const std::string& attributes = "") {
    return "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" " +
           attributes + ">" + body + "</xs:schema>";
  }

  xb::schema_set
  parse_set(const std::string& xsd) {
    xb::expat_reader reader(xsd);
    xb::schema_parser parser;
    xb::schema_set set;
    set.add(parser.parse(reader));
    set.resolve();
    return set;
  }

  grammar
  compile_body(const std::string& body, const std::string& attributes = "") {
    return grammar::compile(parse_set(schema_text(body, attributes)));
  }

  std::vector<validation_error>
  errors_with(const grammar& g, const std::string& xml) {
    xb::expat_reader reader(xml);
    collect_errors errors;
    validate(reader, g, errors);
    return errors.errors();
  }

  // Compiles `body` (no target namespace) and validates `xml`.
  std::vector<validation_error>
  check(const std::string& body, const std::string& xml) {
    return errors_with(compile_body(body), xml);
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

  // True when exactly one error exists, and its message holds `part`.
  bool
  one_error(const std::vector<validation_error>& errors,
            const std::string& part) {
    return errors.size() == 1 && contains(errors[0].message, part);
  }

  std::string
  dump(const std::vector<validation_error>& errors) {
    std::string out;
    for (const auto& e : errors) {
      out += std::to_string(e.line) + ':' + std::to_string(e.column) + ' ' +
             e.path + ' ' + e.message + '\n';
    }
    return out;
  }

} // namespace

// -- The root -------------------------------------------------------------

TEST_CASE("validator: a valid document gives no error",
          "[validation][validator]") {
  const auto errors =
      check(R"(<xs:element name="a" type="xs:int"/>)", "<a>12</a>");
  CHECK(errors.empty());
}

TEST_CASE("validator: an undeclared root element is an error",
          "[validation][validator][root]") {
  const auto errors =
      check(R"(<xs:element name="a" type="xs:int"/>)", "<b>12</b>");
  REQUIRE(one_error(errors, "not declared"));
  CHECK(errors[0].path == "/b");
}

TEST_CASE("validator: an abstract root element is an error",
          "[validation][validator][root]") {
  const auto errors = check(
      R"(<xs:element name="a" type="xs:int" abstract="true"/>)", "<a>12</a>");
  REQUIRE(one_error(errors, "abstract"));
  CHECK(errors[0].path == "/a");
}

TEST_CASE("validator: the subtree of an undeclared root is skipped",
          "[validation][validator][root]") {
  const auto errors =
      check(R"(<xs:element name="a" type="xs:int"/>)", "<b><c/><d>x</d></b>");
  CHECK(errors.size() == 1);
}

// -- The content kinds ----------------------------------------------------

TEST_CASE("validator: empty content allows only white space",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:element name="a"><xs:complexType/></xs:element>)";
  CHECK(check(xsd, "<a/>").empty());
  CHECK(check(xsd, "<a>  \n </a>").empty());
  CHECK(one_error(check(xsd, "<a>x</a>"), "Text is not allowed"));
  CHECK(one_error(check(xsd, "<a><b/></a>"), "Unexpected element"));
}

TEST_CASE("validator: simple content checks the text",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:simpleContent>
          <xs:extension base="xs:int"/>
        </xs:simpleContent>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a>12</a>").empty());
  CHECK(check(xsd, "<a> 12 </a>").empty());
  CHECK(one_error(check(xsd, "<a>x</a>"), "Invalid value"));
  CHECK(one_error(check(xsd, "<a/>"), "Invalid value"));
  CHECK(one_error(check(xsd, "<a>1<b/></a>"), "Child elements"));
}

TEST_CASE("validator: a simpleContent restriction adds its facets",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:simpleContent>
        <xs:extension base="xs:int"/>
      </xs:simpleContent>
    </xs:complexType>
    <xs:complexType name="small">
      <xs:simpleContent>
        <xs:restriction base="base">
          <xs:maxInclusive value="10"/>
        </xs:restriction>
      </xs:simpleContent>
    </xs:complexType>
    <xs:element name="a" type="small"/>)";
  CHECK(check(xsd, "<a>10</a>").empty());
  CHECK(one_error(check(xsd, "<a>11</a>"), "Invalid value"));
  CHECK(one_error(check(xsd, "<a>x</a>"), "Invalid value"));
}

TEST_CASE("validator: element-only content rejects text",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:sequence><xs:element name="b" type="xs:string"/></xs:sequence>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a> <b>x</b> </a>").empty());
  const auto errors = check(xsd, "<a>text<b>x</b></a>");
  REQUIRE(one_error(errors, "Text is not allowed"));
  CHECK(errors[0].path == "/a");
}

TEST_CASE("validator: text is reported once for each element",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:sequence><xs:element name="b" type="xs:string"/></xs:sequence>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a>x<b>y</b>z&amp;w</a>").size() == 1);
}

TEST_CASE("validator: mixed content allows text",
          "[validation][validator][content]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType mixed="true">
        <xs:sequence><xs:element name="b" type="xs:string"/></xs:sequence>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a>one<b>x</b>two</a>").empty());
  CHECK(one_error(check(xsd, "<a>one</a>"), "incomplete"));
}

TEST_CASE("validator: a simple type as element type has no children",
          "[validation][validator][content]") {
  const std::string xsd = R"(<xs:element name="a" type="xs:int"/>)";
  CHECK(one_error(check(xsd, "<a>1<b/></a>"), "Child elements"));
  CHECK(one_error(check(xsd, R"(<a x="1">1</a>)"), "Undeclared attribute"));
  CHECK(check(xsd,
              R"(<a xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
                   xsi:schemaLocation="u v">1</a>)")
            .empty());
}

TEST_CASE("validator: xs:anyType accepts any content",
          "[validation][validator][content]") {
  const std::string xsd = R"(<xs:element name="a"/>)";
  CHECK(check(xsd, R"(<a x="1">text<b><c/></b></a>)").empty());
}

// -- Content models -------------------------------------------------------

TEST_CASE("validator: a sequence needs its order",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:string"/>
        <xs:element name="c" type="xs:string"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><b/><c/></a>").empty());
  const auto errors = check(xsd, "<a><c/><b/></a>");
  REQUIRE(!errors.empty());
  CHECK(contains(errors[0].message, "Unexpected element c"));
  CHECK(contains(errors[0].message, "Expected: b"));
}

TEST_CASE("validator: a choice takes one branch",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:choice>
        <xs:element name="b" type="xs:string"/>
        <xs:element name="c" type="xs:string"/>
      </xs:choice></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><b/></a>").empty());
  CHECK(check(xsd, "<a><c/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><b/><c/></a>").empty());
  CHECK_FALSE(check(xsd, "<a/>").empty());
}

TEST_CASE("validator: an all group takes any order",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:all>
        <xs:element name="b" type="xs:string"/>
        <xs:element name="c" type="xs:string" minOccurs="0"/>
      </xs:all></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><b/><c/></a>").empty());
  CHECK(check(xsd, "<a><c/><b/></a>").empty());
  CHECK(check(xsd, "<a><b/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><c/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><b/><b/></a>").empty());
}

TEST_CASE("validator: an interleave group takes the shuffles",
          "[validation][validator][model]") {
  xb::schema s;
  xb::model_group inner(xb::compositor_kind::interleave);
  inner.add_particle(xb::particle(xb::element_decl(
      xb::qname("", "b"),
      xb::qname("http://www.w3.org/2001/XMLSchema", "string"))));
  inner.add_particle(xb::particle(xb::element_decl(
      xb::qname("", "c"),
      xb::qname("http://www.w3.org/2001/XMLSchema", "string"))));
  s.add_complex_type(xb::complex_type(
      xb::qname("", "aType"), false, false,
      xb::content_type(xb::content_kind::element_only,
                       xb::complex_content(xb::qname(),
                                           xb::derivation_method::restriction,
                                           std::move(inner)))));
  s.add_element(xb::element_decl(xb::qname("", "a"), xb::qname("", "aType")));
  xb::schema_set set;
  set.add(std::move(s));
  const auto g = grammar::compile(set);
  CHECK(errors_with(g, "<a><b/><c/></a>").empty());
  CHECK(errors_with(g, "<a><c/><b/></a>").empty());
  CHECK_FALSE(errors_with(g, "<a><b/></a>").empty());
}

TEST_CASE("validator: occurrence ranges count the children",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:string" minOccurs="2" maxOccurs="3"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK_FALSE(check(xsd, "<a><b/></a>").empty());
  CHECK(check(xsd, "<a><b/><b/></a>").empty());
  CHECK(check(xsd, "<a><b/><b/><b/></a>").empty());
  const auto errors = check(xsd, "<a><b/><b/><b/><b/></a>");
  REQUIRE(one_error(errors, "Unexpected element b"));
  CHECK(errors[0].path == "/a/b[4]");
}

TEST_CASE("validator: element and group references resolve",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="b" type="xs:int"/>
    <xs:group name="g">
      <xs:sequence>
        <xs:element ref="b"/>
        <xs:element name="c" type="xs:string"/>
      </xs:sequence>
    </xs:group>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:group ref="g" maxOccurs="2"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><b>1</b><c/><b>2</b><c/></a>").empty());
  CHECK(one_error(check(xsd, "<a><b>x</b><c/></a>"), "Invalid value"));
  CHECK_FALSE(check(xsd, "<a><b>1</b></a>").empty());
}

TEST_CASE("validator: an extension adds to the base content",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:sequence><xs:element name="b" type="xs:string"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="derived">
      <xs:complexContent>
        <xs:extension base="base">
          <xs:sequence><xs:element name="c" type="xs:string"/></xs:sequence>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="a" type="derived"/>)";
  CHECK(check(xsd, "<a><b/><c/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><c/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><c/><b/></a>").empty());
}

TEST_CASE("validator: a restriction uses its own content",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:sequence>
        <xs:element name="b" type="xs:string" minOccurs="0"/>
        <xs:element name="c" type="xs:string" minOccurs="0"/>
      </xs:sequence>
    </xs:complexType>
    <xs:complexType name="derived">
      <xs:complexContent>
        <xs:restriction base="base">
          <xs:sequence><xs:element name="b" type="xs:string"/></xs:sequence>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="a" type="derived"/>)";
  CHECK(check(xsd, "<a><b/></a>").empty());
  CHECK_FALSE(check(xsd, "<a><b/><c/></a>").empty());
}

TEST_CASE("validator: an element wildcard applies processContents",
          "[validation][validator][model]") {
  const std::string head = R"(
    <xs:element name="known" type="xs:int"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:any processContents=")";
  const std::string tail = R"(" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const std::string strict = head + "strict" + tail;
  const std::string lax = head + "lax" + tail;
  const std::string skip = head + "skip" + tail;
  CHECK(check(strict, "<a><known>1</known></a>").empty());
  CHECK(one_error(check(strict, "<a><known>x</known></a>"), "Invalid value"));
  CHECK(one_error(check(strict, "<a><other/></a>"), "not declared"));
  CHECK(check(lax, "<a><other><x/></other></a>").empty());
  CHECK(one_error(check(lax, "<a><known>x</known></a>"), "Invalid value"));
  CHECK(check(skip, "<a><known>x</known><other/></a>").empty());
}

TEST_CASE("validator: a substitution group member replaces its head",
          "[validation][validator][model]") {
  const std::string xsd = R"(
    <xs:element name="head" type="xs:anyType"/>
    <xs:element name="member" type="xs:int" substitutionGroup="head"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element ref="head" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><head>x</head><member>1</member></a>").empty());
  CHECK(one_error(check(xsd, "<a><member>x</member></a>"), "Invalid value"));
  auto incompatible = xsd;
  incompatible.replace(incompatible.find("xs:anyType"), 10, "xs:string");
  CHECK_FALSE(check(incompatible, "<a><member>1</member></a>").empty());
}

TEST_CASE("validator: a name in a namespace matches by namespace",
          "[validation][validator][model]") {
  const auto g = compile_body(R"(<xs:element name="a" type="xs:int"/>)",
                              R"(targetNamespace="urn:t" xmlns="urn:t")");
  CHECK(errors_with(g, R"(<a xmlns="urn:t">1</a>)").empty());
  const auto errors = errors_with(g, "<a>1</a>");
  REQUIRE(one_error(errors, "not declared"));
  CHECK(errors[0].path == "/a");
}

// -- Errors and recovery --------------------------------------------------

TEST_CASE("validator: paths count the siblings with the same name",
          "[validation][validator][path]") {
  const std::string xsd = R"(
    <xs:element name="order">
      <xs:complexType><xs:sequence>
        <xs:element name="item" maxOccurs="unbounded">
          <xs:complexType><xs:simpleContent>
            <xs:extension base="xs:int">
              <xs:attribute name="id" type="xs:int"/>
            </xs:extension>
          </xs:simpleContent></xs:complexType>
        </xs:element>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto errors =
      check(xsd, R"(<order><item>1</item><item id="x">2</item></order>)");
  REQUIRE(one_error(errors, "Invalid value"));
  CHECK(errors[0].path == "/order/item[2]/@id");
}

TEST_CASE("validator: a path writes a namespace as {uri}local",
          "[validation][validator][path]") {
  const auto g = compile_body(R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)",
                              R"(targetNamespace="urn:t" xmlns="urn:t"
                                 elementFormDefault="qualified")");
  const auto errors = errors_with(g, R"(<a xmlns="urn:t"><b>x</b></a>)");
  REQUIRE(one_error(errors, "Invalid value"));
  CHECK(errors[0].path == "/{urn:t}a/{urn:t}b[1]");
}

TEST_CASE("validator: an error has the line and the column of its event",
          "[validation][validator][path]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto errors = check(xsd, "<a>\n  <b>x</b>\n</a>");
  REQUIRE(one_error(errors, "Invalid value"));
  CHECK(errors[0].line == 2);
  CHECK(errors[0].column >= 2);
}

TEST_CASE("validator: an unexpected element is reported once and skipped",
          "[validation][validator][recovery]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:int"/>
        <xs:element name="c" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  // The unknown element holds a child and bad text.  The reader reports
  // none of them.  The siblings b and c still match.
  const auto errors =
      check(xsd, "<a><b>1</b><x><y>q</y><b>z</b></x><c>2</c></a>");
  REQUIRE(one_error(errors, "Unexpected element x"));
  CHECK(errors[0].path == "/a/x[1]");
}

TEST_CASE("validator: the state before the unexpected element is kept",
          "[validation][validator][recovery]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:int"/>
        <xs:element name="c" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  // d is wrong.  After it, c is still the right next element.
  CHECK(one_error(check(xsd, "<a><b>1</b><d/><c>2</c></a>"),
                  "Unexpected element d"));
}

TEST_CASE("validator: incomplete content names the next elements",
          "[validation][validator][recovery]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="xs:int"/>
        <xs:choice>
          <xs:element name="c" type="xs:int"/>
          <xs:element name="d" type="xs:int"/>
        </xs:choice>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto errors = check(xsd, "<a><b>1</b></a>");
  REQUIRE(one_error(errors, "incomplete"));
  CHECK(contains(errors[0].message, "Expected: c, d"));
  CHECK(errors[0].path == "/a");
}

TEST_CASE("validator: an error in a deep child does not stop the parent",
          "[validation][validator][recovery]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" maxOccurs="unbounded">
          <xs:complexType><xs:sequence>
            <xs:element name="c" type="xs:int"/>
          </xs:sequence></xs:complexType>
        </xs:element>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto errors = check(xsd, "<a><b><c>x</c></b><b/><b><c>y</c></b></a>");
  REQUIRE(errors.size() == 3);
  CHECK(errors[0].path == "/a/b[1]/c[1]");
  CHECK(errors[1].path == "/a/b[2]");
  CHECK(errors[2].path == "/a/b[3]/c[1]");
}

TEST_CASE("validator: throw_on_first_error stops at the first error",
          "[validation][validator][recovery]") {
  const auto g = compile_body(R"(<xs:element name="a" type="xs:int"/>)");
  xb::expat_reader reader("<a>x</a>");
  throw_on_first_error errors;
  CHECK_THROWS_AS(validate(reader, g, errors), invalid_document);
}

// -- Attributes -----------------------------------------------------------

TEST_CASE("validator: required attributes must be present",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:attribute name="x" type="xs:int" use="required"/>
        <xs:attribute name="y" type="xs:int"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a x="1"/>)").empty());
  CHECK(check(xsd, R"(<a x="1" y="2"/>)").empty());
  const auto errors = check(xsd, R"(<a y="2"/>)");
  REQUIRE(one_error(errors, "Missing required attribute x"));
  CHECK(errors[0].path == "/a");
}

TEST_CASE("validator: undeclared attributes are errors",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:element name="a"><xs:complexType/></xs:element>)";
  const auto errors = check(xsd, R"(<a z="1"/>)");
  REQUIRE(one_error(errors, "Undeclared attribute z"));
  CHECK(errors[0].path == "/a/@z");
}

TEST_CASE("validator: the xsi attributes are always allowed",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="T"/>
    <xs:element name="a" type="T" nillable="true"/>)";
  const std::string xsi = "http://www.w3.org/2001/XMLSchema-instance";
  CHECK(check(xsd, "<a xmlns:xsi=\"" + xsi + "\" xsi:nil=\"true\"/>").empty());
  CHECK(check(xsd, "<a xmlns:xsi=\"" + xsi + "\" xsi:type=\"T\"/>").empty());
  CHECK(check(xsd, "<a xmlns:xsi=\"" + xsi +
                       "\" xsi:noNamespaceSchemaLocation=\"u\"/>")
            .empty());
  CHECK_FALSE(
      check(xsd, "<a xmlns:xsi=\"" + xsi + "\" xsi:other=\"1\"/>").empty());
}

TEST_CASE("validator: a prohibited attribute must be absent",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:attribute name="p" use="prohibited"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a/>").empty());
  CHECK_FALSE(check(xsd, R"(<a p="1"/>)").empty());
}

TEST_CASE("validator: an attribute value is checked by its type",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:simpleType name="small">
      <xs:restriction base="xs:int"><xs:maxInclusive value="5"/></xs:restriction>
    </xs:simpleType>
    <xs:element name="a">
      <xs:complexType>
        <xs:attribute name="x" type="small"/>
        <xs:attribute name="any" type="xs:anySimpleType"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a x="5" any="whatever"/>)").empty());
  const auto errors = check(xsd, R"(<a x="6"/>)");
  REQUIRE(one_error(errors, "Invalid value"));
  CHECK(errors[0].path == "/a/@x");
}

TEST_CASE("validator: a fixed attribute keeps its value",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:attribute name="v" type="xs:decimal" fixed="1.0"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a v="1"/>)").empty());
  CHECK(check(xsd, R"(<a v="1.00"/>)").empty());
  CHECK(one_error(check(xsd, R"(<a v="2"/>)"), "fixed"));
  CHECK(check(xsd, "<a/>").empty());
}

TEST_CASE("validator: attribute groups apply with their nested groups",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:attributeGroup name="inner">
      <xs:attribute name="i" type="xs:int" use="required"/>
    </xs:attributeGroup>
    <xs:attributeGroup name="outer">
      <xs:attribute name="o" type="xs:int"/>
      <xs:attributeGroup ref="inner"/>
    </xs:attributeGroup>
    <xs:element name="a">
      <xs:complexType><xs:attributeGroup ref="outer"/></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a i="1" o="2"/>)").empty());
  CHECK(one_error(check(xsd, R"(<a o="2"/>)"), "Missing required attribute i"));
  CHECK(one_error(check(xsd, R"(<a i="x"/>)"), "Invalid value"));
}

TEST_CASE("validator: a global attribute reference uses its declaration",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:attribute name="g" type="xs:int"/>
    <xs:element name="a">
      <xs:complexType><xs:attribute ref="g"/></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a g="1"/>)").empty());
  CHECK(one_error(check(xsd, R"(<a g="x"/>)"), "Invalid value"));
}

TEST_CASE("validator: attributes are inherited along an extension chain",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:attribute name="b" type="xs:int" use="required"/>
    </xs:complexType>
    <xs:complexType name="mid">
      <xs:complexContent>
        <xs:extension base="base">
          <xs:attribute name="m" type="xs:int"/>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
    <xs:complexType name="leaf">
      <xs:complexContent>
        <xs:extension base="mid">
          <xs:attribute name="l" type="xs:int"/>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="a" type="leaf"/>)";
  CHECK(check(xsd, R"(<a b="1" m="2" l="3"/>)").empty());
  CHECK(one_error(check(xsd, R"(<a m="2"/>)"), "Missing required attribute b"));
}

TEST_CASE("validator: a restriction inherits and may prohibit attributes",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:attribute name="keep" type="xs:int"/>
      <xs:attribute name="drop" type="xs:int"/>
    </xs:complexType>
    <xs:complexType name="derived">
      <xs:complexContent>
        <xs:restriction base="base">
          <xs:attribute name="drop" use="prohibited"/>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="a" type="derived"/>)";
  CHECK(check(xsd, R"(<a keep="1"/>)").empty());
  CHECK_FALSE(check(xsd, R"(<a drop="1"/>)").empty());
}

TEST_CASE("validator: a simple-content type inherits its base attributes",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="base">
      <xs:simpleContent>
        <xs:extension base="xs:int">
          <xs:attribute name="u" type="xs:string"/>
        </xs:extension>
      </xs:simpleContent>
    </xs:complexType>
    <xs:complexType name="derived">
      <xs:simpleContent>
        <xs:extension base="base">
          <xs:attribute name="w" type="xs:string"/>
        </xs:extension>
      </xs:simpleContent>
    </xs:complexType>
    <xs:element name="a" type="derived"/>)";
  CHECK(check(xsd, R"(<a u="1" w="2">3</a>)").empty());
}

TEST_CASE("validator: an attribute wildcard allows the names that it permits",
          "[validation][validator][attribute]") {
  // The tests of processContents are in validation_features_test.cpp.
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:anyAttribute namespace="urn:other" processContents="skip"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a xmlns:o="urn:other" o:z="1"/>)").empty());
  CHECK_FALSE(check(xsd, R"(<a z="1"/>)").empty());
}

// -- Element values -------------------------------------------------------

TEST_CASE("validator: a fixed element value is compared as a value",
          "[validation][validator][value]") {
  const std::string xsd = R"(<xs:element name="a" type="xs:decimal"
                                          fixed="1.0"/>)";
  CHECK(check(xsd, "<a>1</a>").empty());
  CHECK(check(xsd, "<a>1.00</a>").empty());
  CHECK(check(xsd, "<a/>").empty());
  CHECK(one_error(check(xsd, "<a>2</a>"), "fixed"));
}

TEST_CASE("validator: a default value needs no check",
          "[validation][validator][value]") {
  const std::string xsd = R"(<xs:element name="a" type="xs:int"
                                          default="7"/>)";
  CHECK(check(xsd, "<a/>").empty());
  CHECK(check(xsd, "<a>3</a>").empty());
  CHECK(one_error(check(xsd, "<a>x</a>"), "Invalid value"));
}

TEST_CASE("validator: xsi:nil needs a nillable element and empty content",
          "[validation][validator][value]") {
  const std::string xsd = R"(
    <xs:element name="a" type="xs:int" nillable="true"/>
    <xs:element name="b" type="xs:int"/>)";
  const std::string xsi =
      " xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"";
  CHECK(check(xsd, "<a" + xsi + " xsi:nil=\"true\"/>").empty());
  CHECK_FALSE(check(xsd, "<a" + xsi + " xsi:nil=\"true\">1</a>").empty());
  CHECK_FALSE(check(xsd, "<b" + xsi + " xsi:nil=\"true\"/>").empty());
}

// -- IDs ------------------------------------------------------------------

TEST_CASE("validator: an ID is unique in the document",
          "[validation][validator][id]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" maxOccurs="unbounded">
          <xs:complexType>
            <xs:attribute name="id" type="xs:ID"/>
          </xs:complexType>
        </xs:element>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<a><b id="x"/><b id="y"/></a>)").empty());
  const auto errors = check(xsd, R"(<a><b id="x"/><b id="x"/></a>)");
  REQUIRE(one_error(errors, "Duplicate ID"));
  CHECK(errors[0].path == "/a/b[2]/@id");
}

TEST_CASE("validator: IDREF and IDREFS must name an ID",
          "[validation][validator][id]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" maxOccurs="unbounded">
          <xs:complexType>
            <xs:attribute name="id" type="xs:ID"/>
            <xs:attribute name="r" type="xs:IDREF"/>
            <xs:attribute name="rs" type="xs:IDREFS"/>
          </xs:complexType>
        </xs:element>
        <xs:element name="t" type="xs:IDREF" minOccurs="0"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  // A reference may come before its ID.
  CHECK(check(xsd, R"(<a><b r="y"/><b id="y" rs="y x"/><b id="x"/></a>)")
            .empty());
  const auto errors = check(xsd, R"(<a><b id="x" r="nope"/></a>)");
  REQUIRE(one_error(errors, "nope"));
  CHECK(errors[0].path == "/a/b[1]/@r");
  CHECK(one_error(check(xsd, R"(<a><b id="x" rs="x z"/></a>)"), "z"));
  CHECK(one_error(check(xsd, R"(<a><b id="x"/><t>q</t></a>)"), "q"));
  CHECK(check(xsd, R"(<a><b id="x"/><t>x</t></a>)").empty());
}

TEST_CASE("validator: an ID type derived by restriction is an ID",
          "[validation][validator][id]") {
  const std::string xsd = R"(
    <xs:simpleType name="myid">
      <xs:restriction base="xs:ID"><xs:maxLength value="3"/></xs:restriction>
    </xs:simpleType>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="b" type="myid" maxOccurs="2"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(one_error(check(xsd, "<a><b>x</b><b>x</b></a>"), "Duplicate ID"));
  CHECK(one_error(check(xsd, "<a><b>abcd</b></a>"), "Invalid value"));
}

// -- The reader paths -----------------------------------------------------

namespace {

  // A hand-written read function.  It stands in for a generated one.  It
  // reads the root element and all its text, and it returns the names that
  // it saw.
  std::vector<std::string>
  read_order(xb::xml_reader& reader) {
    std::vector<std::string> names;
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::start_element) {
        names.push_back(reader.name().local_name());
      }
    }
    return names;
  }

  // A second read function.  It uses the helpers of xml_io.
  std::string
  read_first_text(xb::xml_reader& reader) {
    std::string out;
    if (reader.read()) { out = xb::read_text(reader); }
    while (reader.read()) {}
    return out;
  }

} // namespace

TEST_CASE("validator: a validating_reader feeds a binding function",
          "[validation][validator][reader]") {
  const auto g = compile_body(R"(
    <xs:element name="order">
      <xs:complexType><xs:sequence>
        <xs:element name="n" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)");
  xb::expat_reader raw("<order><n>5</n></order>");
  throw_on_first_error errors;
  validator v(g, errors);
  validating_reader reader(raw, v);
  const auto names = read_order(reader);
  CHECK(names == std::vector<std::string>{"order", "n"});
}

TEST_CASE("validator: a validating_reader throws for an invalid document",
          "[validation][validator][reader]") {
  const auto g = compile_body(R"(
    <xs:element name="order">
      <xs:complexType><xs:sequence>
        <xs:element name="n" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)");
  xb::expat_reader raw("<order><n>five</n></order>");
  throw_on_first_error errors;
  validator v(g, errors);
  validating_reader reader(raw, v);
  CHECK_THROWS_AS(read_order(reader), invalid_document);
}

TEST_CASE("validator: one grammar serves many documents and threads",
          "[validation][validator][reader]") {
  const auto g = compile_body(R"(<xs:element name="a" type="xs:int"/>)");
  std::vector<std::thread> threads;
  std::vector<std::size_t> counts(4);
  for (std::size_t i = 0; i < counts.size(); ++i) {
    threads.emplace_back([&g, &counts, i] {
      for (int round = 0; round < 50; ++round) {
        counts[i] += errors_with(g, "<a>x</a>").size();
        counts[i] += errors_with(g, "<a>1</a>").size();
      }
    });
  }
  for (auto& t : threads)
    t.join();
  for (auto count : counts)
    CHECK(count == 50);
}

// -- Property tests: the purchase order -----------------------------------

namespace {

  const char* const order_xsd = R"(
    <xs:simpleType name="qty">
      <xs:restriction base="xs:int">
        <xs:minInclusive value="1"/><xs:maxInclusive value="99"/>
      </xs:restriction>
    </xs:simpleType>
    <xs:simpleType name="sku">
      <xs:restriction base="xs:string">
        <xs:pattern value="[A-Z]{3}[0-9]{2}"/>
      </xs:restriction>
    </xs:simpleType>
    <xs:complexType name="itemType">
      <xs:simpleContent>
        <xs:extension base="qty">
          <xs:attribute name="sku" type="sku" use="required"/>
        </xs:extension>
      </xs:simpleContent>
    </xs:complexType>
    <xs:complexType name="orderType">
      <xs:sequence>
        <xs:element name="customer" type="xs:string"/>
        <xs:element name="item" type="itemType" maxOccurs="unbounded"/>
        <xs:element name="note" type="xs:string" minOccurs="0"/>
      </xs:sequence>
      <xs:attribute name="id" type="xs:ID" use="required"/>
    </xs:complexType>
    <xs:element name="order" type="orderType"/>)";

  const grammar&
  order_grammar() {
    static const grammar g = compile_body(order_xsd);
    return g;
  }

  struct item {
    std::string sku;
    int qty = 1;
    std::string pad; ///< White space around the quantity (it is collapsed).
  };

  struct order {
    std::string id;
    std::string customer;
    std::vector<item> items;
    std::optional<std::string> note;
  };

  enum class mutation {
    none,
    remove_customer,
    duplicate_note,
    swap_customer_and_item,
    add_attribute,
    bad_quantity,
    remove_sku,
    bad_sku,
    remove_items,
    add_element,
  };

  // The elements of the order, in order, as XML text.
  std::vector<std::string>
  child_texts(const order& o) {
    std::vector<std::string> out;
    out.push_back("<customer>" + o.customer + "</customer>");
    for (const auto& i : o.items) {
      out.push_back("<item sku=\"" + i.sku + "\">" + i.pad +
                    std::to_string(i.qty) + i.pad + "</item>");
    }
    if (o.note) out.push_back("<note>" + *o.note + "</note>");
    return out;
  }

  // A text that is not a quantity: the numbers next to the limits 1 and 99,
  // and the texts that are not integers.
  std::string
  bad_quantity_text(std::size_t pick) {
    switch (pick % 9) {
      case 0:
        return "0";
      case 1:
        return "100";
      case 2:
        return std::to_string(100 + pick);
      case 3:
        return "-" + std::to_string(pick);
      case 4:
        return "abc";
      case 5:
        return "";
      case 6:
        return "1.5";
      case 7:
        return "1 2";
      default:
        return "9999999999999999999";
    }
  }

  // A text that is near the pattern [A-Z]{3}[0-9]{2}, but not in it.
  std::string
  near_sku_text(std::size_t pick) {
    static const char* const near[] = {"ABc12",  "AB12",   "ABCD12", "ABC1",
                                       "ABC123", " ABC12", "ABC12 ", "A1C12"};
    return near[pick % 8];
  }

  // The item to change is `item_pick` (modulo the item count).  The text to
  // use as the wrong value is `text_pick`.  The two draws are independent.
  std::string
  document_of(const order& o, mutation m, std::size_t item_pick,
              std::size_t text_pick) {
    auto children = child_texts(o);
    std::string attributes = " id=\"" + o.id + "\"";
    const std::size_t first_item = 1;
    const std::size_t item_at = first_item + item_pick % o.items.size();
    const std::size_t pick = item_pick;
    switch (m) {
      case mutation::none:
        break;
      case mutation::remove_customer:
        children.erase(children.begin());
        break;
      case mutation::duplicate_note:
        if (o.note) {
          children.push_back(children.back());
        } else {
          children.push_back("<note>n</note>");
          children.push_back("<note>n</note>");
        }
        break;
      case mutation::swap_customer_and_item:
        std::swap(children[0], children[first_item]);
        break;
      case mutation::add_attribute:
        attributes += " bogus=\"1\"";
        break;
      case mutation::bad_quantity: {
        children[item_at] = "<item sku=\"" +
                            o.items[pick % o.items.size()].sku + "\">" +
                            bad_quantity_text(text_pick) + "</item>";
        break;
      }
      case mutation::bad_sku:
        children[item_at] = "<item sku=\"" + near_sku_text(text_pick) + "\">" +
                            std::to_string(o.items[pick % o.items.size()].qty) +
                            "</item>";
        break;
      case mutation::remove_sku:
        children[item_at] = "<item>" +
                            std::to_string(o.items[pick % o.items.size()].qty) +
                            "</item>";
        break;
      case mutation::remove_items:
        children.erase(children.begin() + 1,
                       children.begin() + 1 + std::ptrdiff_t(o.items.size()));
        break;
      case mutation::add_element:
        children.insert(children.begin() + 1, "<extra/>");
        break;
    }
    std::string xml = "<order" + attributes + ">\n";
    for (const auto& c : children)
      xml += "  " + c + "\n";
    return xml + "</order>";
  }

  std::string
  document_of(const order& o, mutation m, std::size_t pick) {
    return document_of(o, m, pick, pick);
  }

  rc::Gen<item>
  gen_item() {
    return rc::gen::apply(
        [](std::string letters, std::string digits, int qty, std::string pad) {
          return item{letters + digits, qty, pad};
        },
        rc::gen::map(rc::gen::container<std::vector<char>>(
                         3, rc::gen::inRange<char>('A', 'Z' + 1)),
                     [](const std::vector<char>& v) {
                       return std::string(v.begin(), v.end());
                     }),
        rc::gen::map(rc::gen::container<std::vector<char>>(
                         2, rc::gen::inRange<char>('0', '9' + 1)),
                     [](const std::vector<char>& v) {
                       return std::string(v.begin(), v.end());
                     }),
        // The limits of the range 1..99 are in the draws.
        rc::gen::oneOf(rc::gen::inRange(1, 100),
                       rc::gen::element(1, 2, 98, 99)),
        rc::gen::element<std::string>("", " ", "\n\t "));
  }

  rc::Gen<order>
  gen_order() {
    return rc::gen::apply(
        [](int id, std::string customer, std::vector<item> items,
           rc::Maybe<std::string> note) {
          return order{"o" + std::to_string(id), std::move(customer),
                       std::move(items),
                       note ? std::optional<std::string>(*note) : std::nullopt};
        },
        rc::gen::inRange(0, 100000),
        rc::gen::element<std::string>("ann", "bob", "carol & co"),
        rc::gen::mapcat(rc::gen::inRange<std::size_t>(1, 6),
                        [](std::size_t n) {
                          return rc::gen::container<std::vector<item>>(
                              n, gen_item());
                        }),
        rc::gen::maybe(rc::gen::element<std::string>("rush", "gift")));
  }

  // The customer text above holds an ampersand.  Escape it for XML.
  std::string
  escaped(std::string xml) {
    for (std::size_t at = xml.find(" & "); at != std::string::npos;
         at = xml.find(" & ", at + 5)) {
      xml.replace(at, 3, " &amp; ");
    }
    return xml;
  }

  std::vector<validation_error>
  via_reader(const grammar& g, const std::string& xml, bool use_helpers) {
    xb::expat_reader raw(xml);
    collect_errors errors;
    validator v(g, errors);
    validating_reader reader(raw, v);
    if (use_helpers) {
      (void)read_first_text(reader);
    } else {
      (void)read_order(reader);
    }
    return errors.errors();
  }

} // namespace

TEST_CASE("law: a member of the language is valid",
          "[validation][validator][law]") {
  CHECK(rc::check("a generated order has no error", [] {
    const auto o = *gen_order();
    const auto xml = escaped(document_of(o, mutation::none, 0));
    RC_LOG() << xml << '\n';
    RC_CLASSIFY(o.items.size() == 1, "one item");
    RC_CLASSIFY(o.items.size() > 3, "many items");
    RC_CLASSIFY(o.note.has_value(), "has note");
    const auto errors = errors_with(order_grammar(), xml);
    RC_LOG() << dump(errors);
    RC_ASSERT(errors.empty());
  }));
}

namespace {

  // The name of a kind of mutation, for the classification of the draws.
  const char*
  mutation_name(mutation m) {
    switch (m) {
      case mutation::none:
        return "none";
      case mutation::remove_customer:
        return "remove customer";
      case mutation::duplicate_note:
        return "duplicate note";
      case mutation::swap_customer_and_item:
        return "swap customer and item";
      case mutation::add_attribute:
        return "add attribute";
      case mutation::bad_quantity:
        return "bad quantity";
      case mutation::remove_sku:
        return "remove sku";
      case mutation::bad_sku:
        return "bad sku";
      case mutation::remove_items:
        return "remove items";
      case mutation::add_element:
        return "add element";
    }
    return "unknown";
  }

  // The error that a mutation must report: a part of the path and a part
  // of the message.
  struct expected_error {
    std::string path;
    std::string message;
  };

  expected_error
  expected_error_of(const order& o, mutation m, std::size_t item_pick) {
    const std::string item_path =
        "/order/item[" + std::to_string(item_pick % o.items.size() + 1) + "]";
    expected_error expected{"/order", "no error"};
    switch (m) {
      case mutation::none:
        break;
      case mutation::remove_customer:
        expected = {"/order", "Expected: customer"};
        break;
      case mutation::duplicate_note:
        expected = {"/order/note[2]", "Unexpected element note"};
        break;
      case mutation::swap_customer_and_item:
        expected = {"/order/item[1]", "Unexpected element item"};
        break;
      case mutation::add_attribute:
        expected = {"/order/@bogus", "Undeclared attribute bogus"};
        break;
      case mutation::bad_quantity:
        expected = {item_path, "Invalid value"};
        break;
      case mutation::remove_sku:
        expected = {item_path, "Missing required attribute sku"};
        break;
      case mutation::bad_sku:
        expected = {item_path + "/@sku", "does not match the pattern"};
        break;
      case mutation::remove_items:
        expected = {"/order", "Expected: item"};
        break;
      case mutation::add_element:
        expected = {"/order/extra[1]", "Unexpected element extra"};
        break;
    }
    return expected;
  }

  bool
  reports(const std::vector<validation_error>& errors,
          const expected_error& expected) {
    return std::any_of(errors.begin(), errors.end(),
                       [&expected](const validation_error& e) {
                         return contains(e.path, expected.path) &&
                                contains(e.message, expected.message);
                       });
  }

} // namespace

TEST_CASE("law: one mutation of a member gives the error of that mutation",
          "[validation][validator][law]") {
  CHECK(rc::check("a mutated order has the expected error", [] {
    const auto o = *gen_order();
    const auto m = *rc::gen::element(
        mutation::remove_customer, mutation::duplicate_note,
        mutation::swap_customer_and_item, mutation::add_attribute,
        mutation::bad_quantity, mutation::remove_sku, mutation::bad_sku,
        mutation::remove_items, mutation::add_element);
    // The item and the wrong text are two independent draws.
    const auto item_pick = *rc::gen::inRange<std::size_t>(0, 50);
    const auto text_pick = *rc::gen::inRange<std::size_t>(0, 50);
    const auto xml = escaped(document_of(o, m, item_pick, text_pick));
    const auto expected = expected_error_of(o, m, item_pick);
    const auto errors = errors_with(order_grammar(), xml);
    RC_LOG() << xml << '\n' << dump(errors);
    RC_TAG(mutation_name(m));
    RC_ASSERT(reports(errors, expected));
  }));
}

namespace {

  // The facets of the type qty, as a model that does not use the schema:
  // an integer (an optional sign and digits, white space around) in 1..99.
  bool
  model_accepts_quantity(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\n\r");
    const auto last = text.find_last_not_of(" \t\n\r");
    bool accepted = false;
    if (first != std::string::npos) {
      std::string number = text.substr(first, last - first + 1);
      if (number.front() == '+' || number.front() == '-') {
        number.insert(number.begin() + 1, '0');
      }
      const bool digits =
          number.find_first_not_of("+-0123456789") == std::string::npos &&
          number.find_first_of("+-", 1) == std::string::npos;
      accepted =
          digits && number.size() <= 4 && number.front() != '-' &&
          std::stoi(number.front() == '+' ? number.substr(1) : number) >= 1 &&
          std::stoi(number.front() == '+' ? number.substr(1) : number) <= 99;
    }
    return accepted;
  }

} // namespace

TEST_CASE("law: the quantity facets agree with an independent model",
          "[validation][validator][law]") {
  CHECK(
      rc::check("a quantity text is valid exactly when the model says so", [] {
        const auto text = *rc::gen::oneOf(
            rc::gen::map(rc::gen::inRange(-3, 104),
                         [](int n) { return std::to_string(n); }),
            rc::gen::element<std::string>("", " ", " 7 ", "+5", "-0", "007",
                                          "1.5", "1e1", "abc", "5 5", "\n99\t",
                                          "100", "0", "+", "-"));
        const auto xml = "<order id=\"o1\"><customer>c</customer><item "
                         "sku=\"ABC12\">" +
                         text + "</item></order>";
        RC_LOG() << xml << '\n';
        RC_ASSERT(errors_with(order_grammar(), xml).empty() ==
                  model_accepts_quantity(text));
      }));
}

TEST_CASE("law: validate() equals a validator behind a validating_reader",
          "[validation][validator][law]") {
  CHECK(rc::check("the error lists are equal for each consumer", [] {
    const auto o = *gen_order();
    const auto m = *rc::gen::element(
        mutation::none, mutation::remove_customer, mutation::duplicate_note,
        mutation::swap_customer_and_item, mutation::add_attribute,
        mutation::bad_quantity, mutation::remove_sku, mutation::remove_items,
        mutation::add_element);
    const auto xml =
        escaped(document_of(o, m, *rc::gen::inRange<std::size_t>(0, 50)));
    RC_LOG() << xml << '\n';
    RC_CLASSIFY(m == mutation::none, "valid");
    const auto direct = errors_with(order_grammar(), xml);
    RC_ASSERT(via_reader(order_grammar(), xml, false) == direct);
    RC_ASSERT(via_reader(order_grammar(), xml, true) == direct);
  }));
}

TEST_CASE("law: throw_on_first_error throws the first collected error",
          "[validation][validator][law]") {
  CHECK(rc::check("the thrown error is the first error", [] {
    const auto o = *gen_order();
    const auto m = *rc::gen::element(
        mutation::none, mutation::remove_customer, mutation::add_attribute,
        mutation::bad_quantity, mutation::remove_sku);
    const auto xml =
        escaped(document_of(o, m, *rc::gen::inRange<std::size_t>(0, 50)));
    const auto all = errors_with(order_grammar(), xml);
    xb::expat_reader reader(xml);
    throw_on_first_error errors;
    if (all.empty()) {
      validate(reader, order_grammar(), errors);
    } else {
      try {
        validate(reader, order_grammar(), errors);
        RC_FAIL("no exception");
      } catch (const invalid_document& e) {
        RC_ASSERT(e.error() == all.front());
      }
    }
  }));
}

TEST_CASE("law: the grammar does not change between documents",
          "[validation][validator][law]") {
  CHECK(rc::check(
      "a grammar that validated other documents agrees with a "
      "fresh grammar",
      [] {
        const auto first = *gen_order();
        const auto second = *gen_order();
        const auto m = *rc::gen::element(mutation::none, mutation::bad_quantity,
                                         mutation::remove_items);
        const auto warm_xml = escaped(document_of(first, m, 3));
        const auto xml = escaped(document_of(second, m, 1));
        const auto fresh = compile_body(order_xsd);
        (void)errors_with(order_grammar(), warm_xml);
        RC_ASSERT(errors_with(order_grammar(), xml) == errors_with(fresh, xml));
      }));
}

TEST_CASE("validator: mutations report the expected paths",
          "[validation][validator][law]") {
  order o;
  o.id = "o1";
  o.customer = "ann";
  o.items = {item{"ABC12", 3, ""}, item{"DEF34", 4, ""}};
  const auto& g = order_grammar();
  CHECK(errors_with(g, document_of(o, mutation::none, 0)).empty());
  const auto bad = errors_with(g, document_of(o, mutation::bad_quantity, 1));
  REQUIRE(bad.size() == 1);
  CHECK(bad[0].path == "/order/item[2]");
  const auto sku = errors_with(g, document_of(o, mutation::remove_sku, 0));
  REQUIRE(sku.size() == 1);
  CHECK(sku[0].path == "/order/item[1]");
  const auto attr = errors_with(g, document_of(o, mutation::add_attribute, 0));
  REQUIRE(attr.size() == 1);
  CHECK(attr[0].path == "/order/@bogus");
}

// -- Attribute uses -------------------------------------------------------

namespace {

  // Compiles `body` in a schema with the target namespace "urn:t" (the
  // prefix t) and validates `xml`.
  std::vector<validation_error>
  check_in_namespace(const std::string& body, const std::string& xml) {
    return errors_with(
        compile_body(body, "targetNamespace=\"urn:t\" xmlns:t=\"urn:t\""), xml);
  }

} // namespace

TEST_CASE("validator: a local attribute without a type accepts each value",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="T"><xs:attribute name="a"/></xs:complexType>
    <xs:element name="e" type="T"/>)";
  CHECK(check(xsd, R"(<e a="x"/>)").empty());
}

TEST_CASE("validator: a local attribute does not take the type of a global "
          "attribute with the same name",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:attribute name="a" type="xs:int"/>
    <xs:complexType name="T"><xs:attribute name="a"/></xs:complexType>
    <xs:element name="e" type="T"/>)";
  CHECK(check(xsd, R"(<e a="x"/>)").empty());
}

TEST_CASE("validator: a restriction can prohibit an attribute of its base",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="B">
      <xs:attribute name="a" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="R">
      <xs:complexContent>
        <xs:restriction base="B">
          <xs:attribute name="a" type="xs:string" use="prohibited"/>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="e" type="R"/>)";
  CHECK(check(xsd, "<e/>").empty());
  CHECK(one_error(check(xsd, R"(<e a="x"/>)"), "Prohibited attribute a"));
}

TEST_CASE("validator: a prohibited reference to a global attribute is "
          "prohibited",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:attribute name="g" type="xs:int"/>
    <xs:element name="e">
      <xs:complexType>
        <xs:attribute ref="g" use="prohibited"/>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<e/>").empty());
  CHECK(one_error(check(xsd, R"(<e g="1"/>)"), "Prohibited attribute g"));
}

TEST_CASE("validator: a wildcard can allow a prohibited attribute name",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="B">
      <xs:attribute name="a" type="xs:string"/>
      <xs:anyAttribute processContents="lax"/>
    </xs:complexType>
    <xs:complexType name="R">
      <xs:complexContent>
        <xs:restriction base="B">
          <xs:attribute name="a" use="prohibited"/>
          <xs:anyAttribute processContents="lax"/>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="e" type="R"/>)";
  CHECK(check(xsd, R"(<e a="x"/>)").empty());
}

TEST_CASE("validator: a fixed value of a global attribute applies through a "
          "reference",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:attribute name="g" type="xs:int" fixed="1"/>
    <xs:element name="e">
      <xs:complexType><xs:attribute ref="g"/></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, R"(<e g="1"/>)").empty());
  CHECK(one_error(check(xsd, R"(<e g="2"/>)"), "fixed"));
}

TEST_CASE("validator: a global attribute is in the target namespace",
          "[validation][validator][attribute][namespace]") {
  const std::string xsd = R"(
    <xs:attribute name="g" type="xs:int"/>
    <xs:element name="e">
      <xs:complexType><xs:attribute ref="t:g" use="required"/></xs:complexType>
    </xs:element>)";
  CHECK(check_in_namespace(xsd, R"(<t:e xmlns:t="urn:t" t:g="1"/>)").empty());
  CHECK(one_error(check_in_namespace(xsd, R"(<t:e xmlns:t="urn:t" t:g="x"/>)"),
                  "Invalid value"));
}

TEST_CASE("validator: a strict attribute wildcard finds a global attribute "
          "in the target namespace",
          "[validation][validator][attribute][namespace]") {
  const std::string xsd = R"(
    <xs:attribute name="g" type="xs:int"/>
    <xs:element name="e">
      <xs:complexType><xs:anyAttribute processContents="strict"/></xs:complexType>
    </xs:element>)";
  CHECK(check_in_namespace(xsd, R"(<t:e xmlns:t="urn:t" t:g="1"/>)").empty());
  CHECK(!check_in_namespace(xsd, R"(<t:e xmlns:t="urn:t" t:g="x"/>)").empty());
}

TEST_CASE("validator: an extension wildcard uses its own processContents "
          "for the names of the base wildcard",
          "[validation][validator][attribute]") {
  const std::string xsd = R"(
    <xs:complexType name="B">
      <xs:anyAttribute namespace="urn:x" processContents="skip"/>
    </xs:complexType>
    <xs:complexType name="D">
      <xs:complexContent>
        <xs:extension base="B">
          <xs:anyAttribute namespace="urn:y" processContents="strict"/>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="b" type="B"/>
    <xs:element name="d" type="D"/>)";
  CHECK(check(xsd, R"(<b xmlns:x="urn:x" x:foo="1"/>)").empty());
  CHECK(one_error(check(xsd, R"(<d xmlns:x="urn:x" x:foo="1"/>)"),
                  "not declared"));
}

// -- Declarations in the schema parser ------------------------------------

TEST_CASE("validator: a local element keeps its fixed value",
          "[validation][validator][element]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:sequence><xs:element name="v" type="xs:int" fixed="5"/></xs:sequence>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><v>5</v></a>").empty());
  CHECK(check(xsd, "<a><v/></a>").empty());
  CHECK(one_error(check(xsd, "<a><v>6</v></a>"), "fixed"));
}

TEST_CASE("validator: local elements with one name and different anonymous "
          "types keep their own types",
          "[validation][validator][element]") {
  const std::string xsd = R"(
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element name="x"><xs:complexType><xs:sequence>
          <xs:element name="p" type="xs:int"/>
        </xs:sequence></xs:complexType></xs:element>
      </xs:sequence></xs:complexType>
    </xs:element>
    <xs:element name="b">
      <xs:complexType><xs:sequence>
        <xs:element name="x"><xs:complexType><xs:sequence>
          <xs:element name="q" type="xs:string"/>
        </xs:sequence></xs:complexType></xs:element>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><x><p>1</p></x></a>").empty());
  CHECK(check(xsd, "<b><x><q>s</q></x></b>").empty());
  CHECK(!check(xsd, "<b><x><p>1</p></x></b>").empty());
  CHECK(!check(xsd, "<a><x><q>s</q></x></a>").empty());
}

TEST_CASE("validator: an element of a substitution group without a type has "
          "the type of the head",
          "[validation][validator][substitution]") {
  const std::string xsd = R"(
    <xs:element name="h" type="xs:int"/>
    <xs:element name="m" substitutionGroup="h"/>
    <xs:element name="n" substitutionGroup="m"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence><xs:element ref="h"/></xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><m>5</m></a>").empty());
  CHECK(!check(xsd, "<a><m>abc</m></a>").empty());
  CHECK(!check(xsd, "<a><n>abc</n></a>").empty());
}

// -- Lax wildcards --------------------------------------------------------

TEST_CASE("validator: a lax wildcard checks the children of an element "
          "without a declaration",
          "[validation][validator][wildcard]") {
  const std::string xsd = R"(
    <xs:element name="g" type="xs:int"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:any processContents="lax"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><unknown><g>1</g><other/></unknown></a>").empty());
  const auto errors = check(xsd, "<a><unknown><g>x</g></unknown></a>");
  REQUIRE(one_error(errors, "Invalid value"));
  CHECK(errors[0].path == "/a/unknown[1]/g[1]");
}

TEST_CASE("validator: a skip wildcard does not check the children",
          "[validation][validator][wildcard]") {
  const std::string xsd = R"(
    <xs:element name="g" type="xs:int"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:any processContents="skip"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(xsd, "<a><unknown><g>x</g></unknown></a>").empty());
}

// -- Open content ---------------------------------------------------------

TEST_CASE("validator: an extension has the open content of its base",
          "[validation][validator][open-content]") {
  const std::string xsd = R"(
    <xs:complexType name="B">
      <xs:openContent mode="interleave"><xs:any processContents="skip"/></xs:openContent>
      <xs:sequence><xs:element name="x" type="xs:int"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="D">
      <xs:complexContent>
        <xs:extension base="B">
          <xs:sequence><xs:element name="y" type="xs:int"/></xs:sequence>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
    <xs:element name="e" type="D"/>)";
  CHECK(check(xsd, "<e><x>1</x><extra/><y>2</y></e>").empty());
  CHECK(!check(xsd, "<e><x>1</x><extra/></e>").empty());
}

// -- QName values: the prefix must be bound ----------------------------------

TEST_CASE("QName: a prefix that is not bound is an error in an attribute",
          "[validation][validator][qname]") {
  const std::string body = R"(
    <xs:element name="r">
      <xs:complexType><xs:attribute name="t" type="xs:QName"/></xs:complexType>
    </xs:element>)";
  CHECK(check(body, "<r t=\"p:x\"/>").size() == 1);
  CHECK(check(body, "<r xmlns:p=\"urn:p\" t=\"p:x\"/>").empty());
  CHECK(check(body, "<r t=\"x\"/>").empty());
  CHECK(check(body, "<r t=\"xml:x\"/>").empty());
}

TEST_CASE("QName: a prefix that is not bound is an error in element text",
          "[validation][validator][qname]") {
  const std::string body = R"(
    <xs:element name="r" type="xs:QName"/>)";
  CHECK(check(body, "<r>p:x</r>").size() == 1);
  CHECK(check(body, "<r xmlns:p=\"urn:p\">p:x</r>").empty());
  CHECK(check(body, "<r>x</r>").empty());
}

TEST_CASE("QName: a list and a union check the prefix of each QName",
          "[validation][validator][qname]") {
  const std::string body = R"(
    <xs:simpleType name="names"><xs:list itemType="xs:QName"/></xs:simpleType>
    <xs:simpleType name="either">
      <xs:union memberTypes="xs:QName xs:int"/>
    </xs:simpleType>
    <xs:element name="l" type="names"/>
    <xs:element name="u" type="either"/>)";
  CHECK(check(body, "<l xmlns:p=\"urn:p\">p:a b</l>").empty());
  CHECK(check(body, "<l xmlns:p=\"urn:p\">p:a q:b</l>").size() == 1);
  CHECK(check(body, "<u>7</u>").empty());
  CHECK(check(body, "<u>q:b</u>").size() == 1);
}

TEST_CASE("QName: a prefix that a closed sibling declares is not bound",
          "[validation][validator][qname]") {
  const std::string body = R"(
    <xs:element name="r">
      <xs:complexType>
        <xs:sequence>
          <xs:element name="a" minOccurs="0">
            <xs:complexType/>
          </xs:element>
          <xs:element name="e" type="xs:QName" minOccurs="0"/>
          <xs:element name="f" minOccurs="0">
            <xs:complexType><xs:attribute name="t" type="xs:QName"/>
            </xs:complexType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
    </xs:element>)";
  CHECK(check(body, "<r><a xmlns:p=\"urn:p\"/><e>p:x</e></r>").size() == 1);
  CHECK(check(body, "<r><a xmlns:p=\"urn:p\"/><f t=\"p:x\"/></r>").size() == 1);
  CHECK(check(body, "<r xmlns:p=\"urn:p\"><a/><e>p:x</e></r>").empty());
  CHECK(check(body, "<r xmlns:p=\"urn:p\"><a/><f t=\"p:x\"/></r>").empty());
}

// -- What the schema parser must keep ---------------------------------------

TEST_CASE("validator: a local element with nillable=\"true\" accepts xsi:nil",
          "[validation][validator][parser]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="a" type="xs:int" nillable="true"/>
      <xs:element name="b" type="xs:int" nillable="1"/>
      <xs:element name="c" type="xs:int"/>
    </xs:sequence></xs:complexType></xs:element>)";
  const std::string xsi =
      "xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"";
  CHECK(check(body, "<r " + xsi +
                        "><a xsi:nil=\"true\"/><b xsi:nil=\"1\"/>"
                        "<c>1</c></r>")
            .empty());
  const auto errors =
      check(body, "<r " + xsi + "><a>1</a><b>1</b><c xsi:nil=\"true\"/></r>");
  INFO(dump(errors));
  CHECK_FALSE(errors.empty());
  CHECK(std::all_of(errors.begin(), errors.end(), [](const auto& e) {
    return e.path.rfind("/r/c", 0) == 0;
  }));
  CHECK(contains(errors.front().message, "not nillable"));
}

TEST_CASE("validator: the whiteSpace facet decides the text of an element",
          "[validation][validator][parser]") {
  const std::string body = R"(
    <xs:simpleType name="s"><xs:restriction base="xs:string">
      <xs:whiteSpace value="collapse"/><xs:enumeration value="a b"/>
    </xs:restriction></xs:simpleType>
    <xs:element name="e" type="s"/>)";
  CHECK(check(body, "<e> a  b </e>").empty());
  CHECK(check(body, "<e>a b</e>").empty());
  CHECK(check(body, "<e>ab</e>").size() == 1);
}

TEST_CASE("validator: patterns of one restriction are alternatives",
          "[validation][validator][parser]") {
  const std::string body = R"(
    <xs:simpleType name="s"><xs:restriction base="xs:string">
      <xs:pattern value="[a-z]+"/><xs:pattern value="[0-9]+"/>
    </xs:restriction></xs:simpleType>
    <xs:element name="e" type="s"/>)";
  CHECK(check(body, "<e>abc</e>").empty());
  CHECK(check(body, "<e>123</e>").empty());
  CHECK(check(body, "<e>a1</e>").size() == 1);
}

TEST_CASE("validator: anyAttribute in simpleContent allows the attributes",
          "[validation][validator][parser]") {
  for (const std::string derivation : {"extension", "restriction"}) {
    CAPTURE(derivation);
    const std::string body =
        "<xs:complexType name=\"u\"><xs:simpleContent><xs:" + derivation +
        " base=\"xs:string\"><xs:anyAttribute namespace=\"##other\" "
        "processContents=\"lax\"/></xs:" +
        derivation +
        "></xs:simpleContent></xs:complexType>"
        "<xs:element name=\"r\" type=\"u\"/>";
    CHECK(check(body, "<r xmlns:o=\"urn:o\" o:x=\"1\">text</r>").empty());
    CHECK(check(body, "<r y=\"1\">text</r>").size() == 1);
  }
}

TEST_CASE("validator: the occurrence of the top compositor is kept",
          "[validation][validator][parser]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType>
      <xs:sequence maxOccurs="1000">
        <xs:element name="a"/><xs:element name="b" minOccurs="0"/>
      </xs:sequence></xs:complexType></xs:element>
    <xs:element name="t"><xs:complexType>
      <xs:sequence minOccurs="2" maxOccurs="3">
        <xs:element name="a"/></xs:sequence>
    </xs:complexType></xs:element>
    <xs:element name="o"><xs:complexType>
      <xs:sequence minOccurs="0"><xs:element name="a"/></xs:sequence>
    </xs:complexType></xs:element>)";
  const auto pairs = [](int count) {
    std::string text = "<r>";
    for (int i = 0; i < count; ++i) {
      text += "<a/><b/>";
    }
    return text + "</r>";
  };
  CHECK(check(body, pairs(1000)).empty());
  CHECK_FALSE(check(body, pairs(1001)).empty());
  CHECK(check(body, "<t><a/></t>").size() == 1);
  CHECK(check(body, "<t><a/><a/></t>").empty());
  CHECK(check(body, "<t><a/><a/><a/></t>").empty());
  CHECK(check(body, "<t><a/><a/><a/><a/></t>").size() == 1);
  CHECK(check(body, "<o/>").empty());
  CHECK(check(body, "<o><a/></o>").empty());
  CHECK(check(body, "<o><a/><a/></o>").size() == 1);
}

TEST_CASE("validator: a local and a global anonymous type with one element "
          "name are two types",
          "[validation][validator][parser]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="a"><xs:complexType>
        <xs:attribute name="local" type="xs:string"/>
      </xs:complexType></xs:element>
    </xs:sequence></xs:complexType></xs:element>
    <xs:element name="a"><xs:complexType>
      <xs:attribute name="global" type="xs:string"/>
    </xs:complexType></xs:element>)";
  CHECK(check(body, "<r><a local=\"x\"/></r>").empty());
  CHECK(check(body, "<a global=\"x\"/>").empty());
  CHECK(check(body, "<r><a global=\"x\"/></r>").size() == 1);
  CHECK(check(body, "<a local=\"x\"/>").size() == 1);
}

TEST_CASE("validator: openContent in a derivation allows the other elements",
          "[validation][validator][parser]") {
  for (const std::string derivation : {"extension", "restriction"}) {
    CAPTURE(derivation);
    const std::string body =
        "<xs:complexType name=\"b\"><xs:sequence>"
        "<xs:element name=\"a\" minOccurs=\"0\"/></xs:sequence>"
        "</xs:complexType>"
        "<xs:complexType name=\"t\"><xs:complexContent><xs:" +
        derivation +
        " base=\"b\"><xs:openContent mode=\"interleave\">"
        "<xs:any namespace=\"##other\" processContents=\"skip\"/>"
        "</xs:openContent><xs:sequence>"
        "<xs:element name=\"a\" minOccurs=\"0\"/></xs:sequence></xs:" +
        derivation +
        "></xs:complexContent></xs:complexType>"
        "<xs:element name=\"r\" type=\"t\"/>";
    CHECK(check(body, "<r xmlns:o=\"urn:o\"><o:z/><a/><o:z/></r>").empty());
    CHECK(check(body, "<r><z/></r>").size() == 1);
  }
}

// -- The text of "Expected" -------------------------------------------------
//
// Laws:
//   - The text names each element that can come next, one time, in the order
//     of the leaves of the type.
//   - When a wildcard can come next, the text says so after the names:
//     "an element that the wildcard allows".  A wildcard that cannot come
//     next is not named.
//   - When no element can come next, the text is "No element is allowed
//     here."

TEST_CASE("validator: the text of Expected names a wildcard that can come next",
          "[validation][validator][expected]") {
  const std::string all_body = R"(
    <xs:element name="r"><xs:complexType><xs:all>
      <xs:element name="a" maxOccurs="unbounded"/>
      <xs:any processContents="skip" maxOccurs="unbounded"/>
    </xs:all></xs:complexType></xs:element>)";
  const auto errors = check(all_body, "<r><a/><a/></r>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message ==
        "The content is incomplete. Expected: a, or an element that the "
        "wildcard allows.");
}

TEST_CASE("validator: the text of Expected has the wildcard alone",
          "[validation][validator][expected]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="a"/>
      <xs:any processContents="skip"/>
    </xs:sequence></xs:complexType></xs:element>)";
  const auto errors = check(body, "<r><a/></r>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message ==
        "The content is incomplete. Expected: an element that the wildcard "
        "allows.");
}

TEST_CASE("validator: the text of Expected leaves out a wildcard that cannot "
          "come next",
          "[validation][validator][expected]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="a"/>
      <xs:any processContents="skip"/>
    </xs:sequence></xs:complexType></xs:element>)";
  const auto errors = check(body, "<r/>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message == "The content is incomplete. Expected: a.");
}

TEST_CASE("validator: the text of Expected names an element one time",
          "[validation][validator][expected]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:choice>
      <xs:sequence><xs:element name="a"/><xs:element name="b"/></xs:sequence>
      <xs:sequence><xs:element name="a"/><xs:element name="c"/></xs:sequence>
    </xs:choice></xs:complexType></xs:element>)";
  const auto errors = check(body, "<r/>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message == "The content is incomplete. Expected: a.");
}

TEST_CASE("validator: the text of Expected names each kind of wildcard",
          "[validation][validator][expected]") {
  // The wildcard follows the element a, so that it is the only choice after
  // a.  Each kind of namespace test and a notQName test must name it.
  for (const std::string any_attributes :
       {"", "namespace=\"##other\"", "namespace=\"##local\"",
        "namespace=\"urn:x urn:y\"", "namespace=\"##targetNamespace\"",
        "namespace=\"##any\" notQName=\"witness\"",
        "namespace=\"##other\" notQName=\"xml:lang\""}) {
    INFO(any_attributes);
    const std::string body =
        "<xs:element name=\"r\"><xs:complexType><xs:sequence>"
        "<xs:element name=\"a\"/>"
        "<xs:any processContents=\"skip\" " +
        any_attributes + "/></xs:sequence></xs:complexType></xs:element>";
    const auto errors = check(body, "<r><a/></r>");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].message ==
          "The content is incomplete. Expected: an element that the wildcard "
          "allows.");
  }
}

TEST_CASE("validator: the text of Expected names a wildcard of the target "
          "namespace",
          "[validation][validator][expected]") {
  const std::string body =
      "<xs:element name=\"r\"><xs:complexType><xs:sequence>"
      "<xs:element name=\"a\"/>"
      "<xs:any processContents=\"skip\" namespace=\"##targetNamespace\"/>"
      "</xs:sequence></xs:complexType></xs:element>";
  const auto g = compile_body(body, "targetNamespace=\"urn:t\" xmlns=\"urn:t\" "
                                    "elementFormDefault=\"qualified\"");
  const auto errors = errors_with(g, "<r xmlns=\"urn:t\"><a/></r>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message ==
        "The content is incomplete. Expected: an element that the wildcard "
        "allows.");
}

namespace {

  // A schema with the element r (no namespace): the element a, then the
  // wildcard `wc`.
  xb::schema_set
  element_then_wildcard(const xb::wildcard& wc) {
    std::vector<xb::particle> particles;
    particles.emplace_back(xb::element_decl(
        xb::qname("", "a"),
        xb::qname("http://www.w3.org/2001/XMLSchema", "string")));
    particles.emplace_back(wc);
    xb::content_type content(
        xb::content_kind::element_only,
        xb::complex_content(xb::qname{}, xb::derivation_method::restriction,
                            xb::model_group(xb::compositor_kind::sequence,
                                            std::move(particles))));
    xb::schema s;
    s.add_complex_type(xb::complex_type(xb::qname("", "RType"), false, false,
                                        std::move(content)));
    s.add_element(xb::element_decl(xb::qname("", "r"), xb::qname("", "RType")));
    xb::schema_set set;
    set.add(std::move(s));
    set.resolve();
    return set;
  }

} // namespace

TEST_CASE("validator: the text of Expected names a wildcard whose notQName "
          "excludes the name witness",
          "[validation][validator][expected]") {
  // The witness of a wildcard uses a local name that notQName does not
  // exclude (see wildcard_witness.hpp).  This wildcard has no target
  // namespace.  notQName excludes the name "witness" in the no namespace
  // and in the namespace "urn:xb:witness".  The wildcard still accepts other
  // names, so the text must name it.
  xb::wildcard wc;
  wc.process = xb::process_contents::skip;
  wc.except_names = {xb::qname("", "witness"),
                     xb::qname("urn:xb:witness", "witness")};
  const auto g = grammar::compile(element_then_wildcard(wc));
  const auto errors = errors_with(g, "<r><a/></r>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message ==
        "The content is incomplete. Expected: an element that the wildcard "
        "allows.");
  // The wildcard still accepts a name that is not excluded.
  CHECK(errors_with(g, "<r><a/><other/></r>").empty());
  CHECK_FALSE(errors_with(g, "<r><a/><witness/></r>").empty());
}

TEST_CASE("validator: the text of Expected names an element and a wildcard "
          "that both come next",
          "[validation][validator][expected]") {
  const std::string body =
      "<xs:element name=\"r\"><xs:complexType><xs:sequence>"
      "<xs:element name=\"a\"/>"
      "<xs:choice><xs:element name=\"b\"/>"
      "<xs:any processContents=\"skip\" namespace=\"##other\"/></xs:choice>"
      "<xs:element name=\"c\"/>"
      "</xs:sequence></xs:complexType></xs:element>";
  const auto errors = check(body, "<r><a/></r>");
  REQUIRE(errors.size() == 1);
  CHECK(errors[0].message ==
        "The content is incomplete. Expected: b, or an element that the "
        "wildcard allows.");
}

// -- The witness of a wildcard (wildcard_witness.hpp)
//
// The laws use a reference model.  It reads only the fields of the wildcard
// (ns_constraint, namespaces, except_namespaces, except_names) and the home
// namespace.  It does not call wildcard_name_test() or name_test.
//
//   - accepts(wc, home, n) is true when the namespace of n is allowed by the
//     constraint and is not in except_namespaces, and n is not in
//     except_names.  The tokens ##local and ##targetNamespace are resolved.
//   - has_name(wc, home) is false only for an enumerated wildcard whose
//     namespaces are all excluded.  Any other wildcard accepts a name in a
//     fresh namespace with a fresh local name.
//
// Laws:
//   - When witness_of(t, wc, home) has a value n, then accepts(wc, home, n),
//     and t.matches(n).
//   - witness_of() has a value exactly when has_name(wc, home).  So the
//     witness is complete: a notQName or a notNamespace cannot hide a
//     wildcard that accepts a name.
//   - The namespace of the witness is the first namespace of
//     witness_namespaces(wc, home) that the reference allows.
//   - ##other needs a candidate in a namespace that is not the namespace of
//     the schema and is not "": the last candidate.
//   - The validator names a wildcard in the text of Expected exactly when
//     has_name(wc, home).

namespace {

  using xb::validation::detail::wildcard_name_test;
  using xb::validation::detail::witness_namespaces;
  using xb::validation::detail::witness_of;

  // "urn:xb:witnessx" makes the search for a fresh namespace take a second
  // round when the list also has "urn:xb:witness".
  const std::vector<std::string> witness_pool_namespaces = {
      "", "urn:h", "urn:a", "urn:xb:witness", "urn:xb:witnessx"};

  // The pool of namespaces for namespace="..." and notNamespace="...": it
  // also has the two tokens.
  const std::vector<std::string> witness_pool_with_tokens = {
      "",
      "urn:h",
      "urn:a",
      "urn:xb:witness",
      "urn:xb:witnessx",
      "##local",
      "##targetNamespace"};

  std::string
  resolved(const std::string& entry, const std::string& home) {
    return entry == "##targetNamespace" ? home
           : entry == "##local"         ? std::string()
                                        : entry;
  }

  bool
  listed(const std::vector<std::string>& entries, const std::string& uri,
         const std::string& home) {
    return std::any_of(
        entries.begin(), entries.end(),
        [&](const std::string& entry) { return resolved(entry, home) == uri; });
  }

  // The reference: does the namespace part of the wildcard allow `uri`?
  bool
  namespace_allowed(const xb::wildcard& wc, const std::string& home,
                    const std::string& uri) {
    const bool constraint =
        wc.ns_constraint == xb::wildcard_ns_constraint::any ? true
        : wc.ns_constraint == xb::wildcard_ns_constraint::other
            ? (uri != home && !uri.empty())
            : listed(wc.namespaces, uri, home);
    return constraint && !listed(wc.except_namespaces, uri, home);
  }

  bool
  accepts(const xb::wildcard& wc, const std::string& home,
          const xb::qname& name) {
    return namespace_allowed(wc, home, name.namespace_uri()) &&
           std::find(wc.except_names.begin(), wc.except_names.end(), name) ==
               wc.except_names.end();
  }

  bool
  has_name(const xb::wildcard& wc, const std::string& home) {
    if (wc.ns_constraint == xb::wildcard_ns_constraint::enumerated) {
      return std::any_of(wc.namespaces.begin(), wc.namespaces.end(),
                         [&](const std::string& entry) {
                           return namespace_allowed(wc, home,
                                                    resolved(entry, home));
                         });
    } else {
      return true;
    }
  }

  rc::Gen<std::vector<std::string>>
  gen_namespace_list() {
    // The empty list is common, so that a list of no namespace (a test that
    // matches nothing) is in the sample.
    return rc::gen::oneOf(rc::gen::just(std::vector<std::string>{}),
                          rc::gen::container<std::vector<std::string>>(
                              rc::gen::elementOf(witness_pool_with_tokens)));
  }

  // The names that notQName can hold: the local names "witness",
  // "witness_" and "witness__" (so that the search for a fresh local name
  // takes several rounds) in each namespace of the pool, and "other".
  rc::Gen<std::vector<xb::qname>>
  gen_excluded_names() {
    const auto name = rc::gen::apply(
        [](std::string uri, std::string local) {
          return xb::qname(std::move(uri), std::move(local));
        },
        rc::gen::elementOf(witness_pool_namespaces),
        rc::gen::element<std::string>("witness", "witness_", "witness__",
                                      "other"));
    return rc::gen::container<std::vector<xb::qname>>(name);
  }

  rc::Gen<xb::wildcard>
  gen_wildcard() {
    return rc::gen::apply(
        [](int constraint, std::vector<std::string> namespaces,
           std::vector<std::string> not_namespaces,
           std::vector<xb::qname> excluded) {
          xb::wildcard wc;
          wc.ns_constraint = constraint == 0 ? xb::wildcard_ns_constraint::any
                             : constraint == 1
                                 ? xb::wildcard_ns_constraint::other
                                 : xb::wildcard_ns_constraint::enumerated;
          wc.namespaces = std::move(namespaces);
          wc.except_namespaces = std::move(not_namespaces);
          wc.except_names = std::move(excluded);
          return wc;
        },
        // The enumerated wildcard is the most common kind: it is the only
        // kind that can accept no name.
        rc::gen::element(0, 1, 2, 2, 2), gen_namespace_list(),
        gen_namespace_list(), gen_excluded_names());
  }

} // namespace

TEST_CASE("law: a witness is a name that the test of the wildcard matches",
          "[validation][validator][witness][law]") {
  CHECK(rc::check("witness_of(t) is a name that the reference accepts", [] {
    const auto wc = *gen_wildcard();
    const auto home = *rc::gen::elementOf(witness_pool_namespaces);
    const auto test = wildcard_name_test(wc, home);
    const auto witness = witness_of(test, wc, home);
    RC_CLASSIFY(witness.has_value(), "a witness");
    RC_CLASSIFY(!witness.has_value(), "no witness");
    RC_CLASSIFY(!wc.except_names.empty(), "notQName has names");
    RC_CLASSIFY(!wc.except_namespaces.empty(), "notNamespace has entries");
    RC_CLASSIFY(wc.ns_constraint == xb::wildcard_ns_constraint::other,
                "##other");
    RC_CLASSIFY(witness && witness->local_name() != "witness",
                "the local name took more than one round");
    // The witness is in the fresh namespace, and the search for it took a
    // second round (it is the last namespace of witness_namespaces()).
    RC_CLASSIFY(witness &&
                    witness->namespace_uri() ==
                        witness_namespaces(wc, home).back() &&
                    witness->namespace_uri() != "urn:xb:witness",
                "the fresh namespace took more than one round");
    if (witness) {
      RC_ASSERT(test.matches(*witness));
      RC_ASSERT(accepts(wc, home, *witness));
      // The fresh local name is not the local name of any name in notQName.
      RC_ASSERT(std::none_of(wc.except_names.begin(), wc.except_names.end(),
                             [&](const xb::qname& name) {
                               return name.local_name() ==
                                      witness->local_name();
                             }));
    }
  }));
}

TEST_CASE("law: a witness exists exactly when the wildcard accepts a name",
          "[validation][validator][witness][law]") {
  CHECK(rc::check("witness_of(t) has a value iff has_name", [] {
    const auto wc = *gen_wildcard();
    const auto home = *rc::gen::elementOf(witness_pool_namespaces);
    const auto witness = witness_of(wildcard_name_test(wc, home), wc, home);
    RC_CLASSIFY(has_name(wc, home), "the wildcard accepts a name");
    RC_CLASSIFY(!has_name(wc, home), "the wildcard accepts no name");
    RC_CLASSIFY(has_name(wc, home) && !wc.except_names.empty(),
                "accepts a name, and notQName has names");
    RC_ASSERT(witness.has_value() == has_name(wc, home));
  }));
}

TEST_CASE("law: the witness is in the first namespace that the reference "
          "allows",
          "[validation][validator][witness][law]") {
  CHECK(rc::check("the namespace of the witness is the first allowed", [] {
    const auto wc = *gen_wildcard();
    const auto home = *rc::gen::elementOf(witness_pool_namespaces);
    const auto witness = witness_of(wildcard_name_test(wc, home), wc, home);
    RC_PRE(witness.has_value());
    const auto candidates = witness_namespaces(wc, home);
    const auto first = std::find_if(candidates.begin(), candidates.end(),
                                    [&](const std::string& uri) {
                                      return namespace_allowed(wc, home, uri);
                                    });
    RC_CLASSIFY(first == candidates.begin(), "the first candidate");
    RC_CLASSIFY(first != candidates.begin(), "a later candidate");
    RC_ASSERT(first != candidates.end());
    RC_ASSERT(*first == witness->namespace_uri());
  }));
}

TEST_CASE("law: the text of Expected names a wildcard exactly when it accepts "
          "a name",
          "[validation][validator][witness][expected][law]") {
  CHECK(rc::check("Expected names the wildcard iff has_name", [] {
    auto wc = *gen_wildcard();
    wc.process = xb::process_contents::skip;
    const auto g = grammar::compile(element_then_wildcard(wc));
    const auto errors = errors_with(g, "<r><a/></r>");
    RC_PRE(errors.size() == 1);
    RC_CLASSIFY(has_name(wc, ""), "the wildcard accepts a name");
    RC_CLASSIFY(!has_name(wc, ""), "the wildcard accepts no name");
    const std::string expected =
        has_name(wc, "")
            ? "The content is incomplete. Expected: an element that the "
              "wildcard allows."
            : "The content is incomplete. No element is allowed here.";
    RC_ASSERT(errors[0].message == expected);
  }));
}

TEST_CASE("witness_of: a notQName that excludes the name witness in each "
          "candidate namespace does not hide the wildcard",
          "[validation][validator][witness]") {
  xb::wildcard wc;
  wc.except_names = {xb::qname("urn:h", "witness"), xb::qname("", "witness"),
                     xb::qname("urn:xb:witness", "witness")};
  const auto test = wildcard_name_test(wc, "urn:h");
  CHECK(test.matches(xb::qname("urn:h", "other")));
  const auto witness = witness_of(test, wc, "urn:h");
  REQUIRE(witness.has_value());
  CHECK(test.matches(*witness));
}

TEST_CASE("witness_of: ##other needs the namespace urn:xb:witness",
          "[validation][validator][witness]") {
  xb::wildcard wc;
  wc.ns_constraint = xb::wildcard_ns_constraint::other;
  const auto test = wildcard_name_test(wc, "urn:h");
  const auto candidates = witness_namespaces(wc, "urn:h");
  // Only the last candidate is in ##other.
  std::size_t accepted = 0;
  for (const auto& uri : candidates) {
    accepted += test.matches(xb::qname(uri, "witness")) ? 1 : 0;
  }
  CHECK(accepted == 1);
  const auto witness = witness_of(test, wc, "urn:h");
  REQUIRE(witness.has_value());
  CHECK(witness->namespace_uri() == "urn:xb:witness");
}

TEST_CASE("witness_of: the fresh namespace is not a namespace that the "
          "wildcard excludes",
          "[validation][validator][witness]") {
  xb::wildcard wc;
  wc.ns_constraint = xb::wildcard_ns_constraint::other;
  wc.except_namespaces = {"urn:xb:witness"};
  const auto test = wildcard_name_test(wc, "urn:h");
  const auto witness = witness_of(test, wc, "urn:h");
  REQUIRE(witness.has_value());
  CHECK(test.matches(*witness));
}

// -- Cost bounds: a document must not make the validator slow ---------------
//
// Laws:
//   - A parent with many different child names is correct: 40000 children
//     with 40000 different names, under a wildcard, have no error.  The cost
//     of the count is bounded by the counter_table (see its tests below): at
//     most 16 keys in the vector, and the others in a hash table.
//   - A path has at most 16 element steps from the root.  A longer path keeps
//     the first 8 steps and the last 8 steps and shows "/..." for the
//     others.  So the cost of one error does not depend on the depth.  (The
//     path_builder tests below check the shape of the path.)
//   - An ID that no element has gives one error, however many references name
//     it.  The error has the place of the first reference.  The errors come
//     in the order of the first references.  (The id_table tests below count
//     the entries and the paths that a value makes.)
//   - A content model whose derivative grows without a bound gives one error
//     ("too complex"), and the validator skips the element.  The validator
//     does not report each of the 20000 children, so the work stops at the
//     cap.
// No test in this section measures time.  A count, a size or an output is
// the measure.

namespace {

  std::string
  repeated(const std::string& text, std::size_t count) {
    std::string out;
    out.reserve(text.size() * count);
    for (std::size_t i = 0; i < count; ++i)
      out += text;
    return out;
  }

  const std::string nested_a_schema = R"(
    <xs:element name="a">
      <xs:complexType>
        <xs:sequence><xs:element ref="a" minOccurs="0"/></xs:sequence>
        <xs:attribute name="x" use="required"/>
        <xs:attribute name="refs" type="xs:IDREFS"/>
      </xs:complexType>
    </xs:element>)";

  // The path of `depth` nested elements a, as the reader writes it when
  // nothing is shortened.
  std::string
  full_path(std::size_t depth) {
    return "/a" + repeated("/a[1]", depth - 1);
  }

} // namespace

TEST_CASE("validator: children with many different names have no error",
          "[validation][validator][cost]") {
  const std::string xsd = R"(
    <xs:element name="r">
      <xs:complexType><xs:sequence>
        <xs:any processContents="skip" minOccurs="0" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  std::string xml = "<r>";
  for (std::size_t i = 0; i < 40000; ++i)
    xml += "<e" + std::to_string(i) + "/>";
  xml += "</r>";
  const auto g = compile_body(xsd);
  const auto errors = errors_with(g, xml);
  CHECK(errors.empty());
}

TEST_CASE("validator: the positions of unknown siblings are still counted",
          "[validation][validator][cost]") {
  const std::string xsd = R"(
    <xs:element name="r">
      <xs:complexType><xs:sequence>
        <xs:any processContents="strict" minOccurs="0" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto errors = check(xsd, "<r><p/><q/><p/><q/><p/></r>");
  REQUIRE(errors.size() == 5);
  CHECK(errors[0].path == "/r/p[1]");
  CHECK(errors[1].path == "/r/q[1]");
  CHECK(errors[2].path == "/r/p[2]");
  CHECK(errors[3].path == "/r/q[2]");
  CHECK(errors[4].path == "/r/p[3]");
}

TEST_CASE("law: the position of a child is the count of its name so far",
          "[validation][validator][cost][law]") {
  // The even names have a global declaration with an int type, so a child
  // with such a name has an error from its text.  The odd names have none,
  // and the strict wildcard rejects them.  Each error shows the position of
  // its child.  The reference is a map from the name to the count.  More
  // than 16 different names reach the hash table of the counter.
  std::string body = R"(<xs:element name="r"><xs:complexType><xs:sequence>
      <xs:any processContents="strict" minOccurs="0" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType></xs:element>)";
  for (int i = 0; i < 40; i += 2)
    body += "<xs:element name=\"n" + std::to_string(i) + "\" type=\"xs:int\"/>";
  const auto g = compile_body(body);
  CHECK(rc::check("positions equal the reference", [&g] {
    const auto names =
        *rc::gen::container<std::vector<int>>(rc::gen::inRange(0, 40));
    std::string xml = "<r>";
    std::map<int, std::size_t> seen;
    std::vector<std::string> expected;
    for (const int n : names) {
      const bool declared = n % 2 == 0;
      xml += declared
                 ? "<n" + std::to_string(n) + ">x</n" + std::to_string(n) + ">"
                 : "<n" + std::to_string(n) + "/>";
      expected.push_back("/r/n" + std::to_string(n) + "[" +
                         std::to_string(++seen[n]) + "]");
    }
    xml += "</r>";
    const auto errors = errors_with(g, xml);
    RC_ASSERT(errors.size() == expected.size());
    for (std::size_t i = 0; i < errors.size(); ++i) {
      RC_ASSERT(errors[i].path == expected[i]);
    }
  }));
}

TEST_CASE("validator: a path of 16 element steps is not shortened",
          "[validation][validator][cost]") {
  const auto errors =
      check(nested_a_schema, repeated("<a>", 16) + repeated("</a>", 16));
  REQUIRE(errors.size() == 16);
  CHECK(errors.back().path == full_path(16));
}

TEST_CASE("validator: a longer path keeps the first 8 and the last 8 steps",
          "[validation][validator][cost]") {
  const auto errors =
      check(nested_a_schema, repeated("<a>", 17) + repeated("</a>", 17));
  REQUIRE(errors.size() == 17);
  CHECK(errors.back().path ==
        "/a" + repeated("/a[1]", 7) + "/..." + repeated("/a[1]", 8));
}

TEST_CASE("law: a path keeps all steps to 16, and the first 8 and last 8 "
          "after that",
          "[validation][validator][cost][law]") {
  CHECK(
      rc::check("the path of the element at depth k equals the reference", [] {
        const std::size_t depth = *rc::gen::inRange<std::size_t>(1, 60);
        const auto errors = check(nested_a_schema, repeated("<a>", depth) +
                                                       repeated("</a>", depth));
        RC_ASSERT(errors.size() == depth);
        for (std::size_t k = 1; k <= depth; ++k) {
          const std::string expected =
              k <= 16
                  ? full_path(k)
                  : "/a" + repeated("/a[1]", 7) + "/..." + repeated("/a[1]", 8);
          RC_ASSERT(errors[k - 1].path == expected);
        }
      }));
}

namespace {

  // The elements n of the law below.  Each has an ID, or not, and the words
  // of an IDREFS value, or no value when the list is empty.
  const std::string id_schema = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="n" minOccurs="0" maxOccurs="unbounded">
        <xs:complexType>
          <xs:attribute name="id" type="xs:ID"/>
          <xs:attribute name="refs" type="xs:IDREFS"/>
        </xs:complexType>
      </xs:element>
    </xs:sequence></xs:complexType></xs:element>)";

  struct id_element {
    std::optional<char> defined;
    std::vector<char> referenced;
  };

  std::string
  id_document(const std::vector<id_element>& elements) {
    std::string xml = "<r>";
    for (const auto& element : elements) {
      xml += "<n";
      if (element.defined)
        xml += std::string(" id=\"") + *element.defined + '"';
      if (!element.referenced.empty()) {
        xml += " refs=\"";
        for (const char word : element.referenced)
          xml += std::string(1, word) + " ";
        xml += '"';
      }
      xml += "/>";
    }
    return xml + "</r>";
  }

  // The letters of the alphabet in a random order: sorted by random keys.
  std::string
  shuffled(const std::string& alphabet) {
    const auto keys = *rc::gen::container<std::vector<std::size_t>>(
        alphabet.size(), rc::gen::arbitrary<std::size_t>());
    std::vector<std::size_t> indexes(alphabet.size());
    for (std::size_t i = 0; i < indexes.size(); ++i)
      indexes[i] = i;
    std::sort(indexes.begin(), indexes.end(),
              [&](std::size_t a, std::size_t b) {
                return std::pair{keys[a], a} < std::pair{keys[b], b};
              });
    std::string order;
    for (const std::size_t i : indexes)
      order += alphabet[i];
    return order;
  }

  // The elements: the IDs are different (one letter in a shuffled alphabet
  // for each element), and each element can have any of the letters as a
  // reference, the letters of IDs that no element has too.
  std::vector<id_element>
  gen_id_elements() {
    const std::string alphabet = "pqrstuvw";
    const auto count = *rc::gen::inRange<std::size_t>(1, alphabet.size() + 1);
    const auto order = shuffled(alphabet);
    std::vector<id_element> elements(count);
    for (std::size_t i = 0; i < count; ++i) {
      if (*rc::gen::arbitrary<bool>()) elements[i].defined = order[i];
      elements[i].referenced = *rc::gen::container<std::vector<char>>(
          *rc::gen::inRange<std::size_t>(0, 5), rc::gen::elementOf(alphabet));
    }
    return elements;
  }

  // An ID that is missing, with the number of the first element that names it.
  struct missing_id {
    char id;
    std::size_t element_number;
  };

  // The reference: the distinct words in order of first use (the order of
  // the document), less the IDs that an element has.
  std::vector<missing_id>
  reference_missing(const std::vector<id_element>& elements) {
    std::string defined;
    for (const auto& element : elements) {
      if (element.defined) defined += *element.defined;
    }
    std::string seen;
    std::vector<missing_id> missing;
    for (std::size_t i = 0; i < elements.size(); ++i) {
      for (const char word : elements[i].referenced) {
        if (seen.find(word) == std::string::npos) {
          seen += word;
          if (defined.find(word) == std::string::npos)
            missing.push_back({word, i + 1});
        }
      }
    }
    return missing;
  }

  // True when a reference stands in an element that comes before the element
  // that has the ID.
  bool
  has_forward_reference(const std::vector<id_element>& elements) {
    for (std::size_t j = 0; j < elements.size(); ++j) {
      for (const char word : elements[j].referenced) {
        for (std::size_t i = j + 1; i < elements.size(); ++i) {
          if (elements[i].defined == word) return true;
        }
      }
    }
    return false;
  }

  bool
  has_backward_reference(const std::vector<id_element>& elements) {
    for (std::size_t j = 0; j < elements.size(); ++j) {
      for (const char word : elements[j].referenced) {
        for (std::size_t i = 0; i < j; ++i) {
          if (elements[i].defined == word) return true;
        }
      }
    }
    return false;
  }

} // namespace

TEST_CASE("law: one error for each distinct missing IDREF, in order of first "
          "use",
          "[validation][validator][id][law]") {
  // Law: the errors are the distinct referenced words, in order of first use,
  // less the IDs that an element has, wherever the element stands (before or
  // after the first reference).  Each error has the place of its first
  // reference.
  const auto g = compile_body(id_schema);
  CHECK(rc::check("the errors equal the reference", [&g] {
    const auto elements = gen_id_elements();
    const auto expected = reference_missing(elements);
    const auto errors = errors_with(g, id_document(elements));
    RC_CLASSIFY(!expected.empty(), "some ID is missing");
    RC_CLASSIFY(expected.empty(), "no ID is missing");
    RC_CLASSIFY(has_forward_reference(elements), "a reference before its ID");
    RC_CLASSIFY(has_backward_reference(elements), "a reference after its ID");
    RC_LOG() << id_document(elements) << '\n' << dump(errors);
    RC_ASSERT(errors.size() == expected.size());
    for (std::size_t i = 0; i < errors.size(); ++i) {
      RC_ASSERT(contains(errors[i].message,
                         "'" + std::string(1, expected[i].id) + "'"));
      RC_ASSERT(errors[i].path ==
                "/r/n[" + std::to_string(expected[i].element_number) +
                    "]/@refs");
    }
  }));
}

TEST_CASE("validator: the size of an error does not depend on the depth",
          "[validation][validator][cost]") {
  const std::size_t depth = 3000;
  const auto errors =
      check(nested_a_schema, repeated("<a>", depth) + repeated("</a>", depth));
  REQUIRE(errors.size() == depth);
  CHECK(std::all_of(errors.begin(), errors.end(),
                    [](const auto& e) { return e.path.size() < 200; }));
}

TEST_CASE("validator: one error for each missing ID, at its first reference",
          "[validation][validator][cost][id]") {
  const auto errors =
      check(nested_a_schema,
            R"(<a x="1" refs="q p q p q"><a x="1" refs="q r"/></a>)");
  REQUIRE(errors.size() == 3);
  CHECK(contains(errors[0].message, "'q'"));
  CHECK(errors[0].path == "/a/@refs");
  CHECK(contains(errors[1].message, "'p'"));
  CHECK(errors[1].path == "/a/@refs");
  CHECK(contains(errors[2].message, "'r'"));
  CHECK(errors[2].path == "/a/a[1]/@refs");
}

TEST_CASE("validator: many words of one IDREFS value give one error",
          "[validation][validator][cost][id]") {
  const std::size_t depth = 2000;
  const std::string words = repeated("w ", 20000);
  const std::string xml = repeated("<a x=\"1\">", depth - 1) +
                          "<a x=\"1\" refs=\"" + words + "\"/>" +
                          repeated("</a>", depth - 1);
  const auto g = compile_body(nested_a_schema);
  const auto errors = errors_with(g, xml);
  REQUIRE(errors.size() == 1);
  CHECK(contains(errors[0].message, "'w'"));
  CHECK(errors[0].path.size() < 200);
}

TEST_CASE("validator: a content model that grows too much is an error",
          "[validation][validator][cost]") {
  // The counts 3 to 4, repeated 1 to 1000000 times, do not join into one
  // range.  The derivative has a state for each total, so it grows with the
  // number of children.
  const std::string xsd = R"(
    <xs:element name="w">
      <xs:complexType><xs:sequence>
        <xs:element name="r">
          <xs:complexType><xs:sequence>
            <xs:sequence minOccurs="1" maxOccurs="1000000">
              <xs:element name="a" minOccurs="3" maxOccurs="4"/>
            </xs:sequence>
          </xs:sequence></xs:complexType>
        </xs:element>
        <xs:element name="s" type="xs:int"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  const auto schemas = parse_set(schema_text(xsd));
  const auto g = grammar::compile(schemas);
  const auto valid = "<w><r>" + repeated("<a/>", 5000) + "</r><s>1</s></w>";
  const auto limited = errors_with(g, valid);
  REQUIRE(limited.size() == 1);
  CHECK(contains(limited.front().message, "too complex"));
  xb::validation::grammar_options options;
  options.state_size_floor = 50000;
  const auto larger = grammar::compile(schemas, options);
  options.state_size_floor = 0;
  CHECK(errors_with(larger, valid).empty());
  options.state_size_factor = 1;
  const auto small = grammar::compile(schemas, options);
  const auto short_xml = "<w><r>" + repeated("<a/>", 12) + "</r><s>1</s></w>";
  CHECK(errors_with(g, short_xml).empty());
  CHECK_FALSE(errors_with(small, short_xml).empty());
  const std::string xml =
      "<w><r>" + repeated("<a/>", 20000) + "</r><s>x</s></w>";
  const auto errors = errors_with(g, xml);
  // One error for the element r, and none for its other children.
  REQUIRE(errors.size() == 2);
  CHECK(contains(errors[0].message, "too complex"));
  CHECK(errors[0].path == "/w/r[1]");
  // The validator goes on with the sibling after the element that it skipped.
  CHECK(contains(errors[1].message, "Invalid value"));
}

// -- The units of the validator ----------------------------------------------
//
// The validator uses three small units, each in its own header under
// src/lib/validation.  The tests below check each unit alone, with a
// reference that does not use the unit.
//
// counter_table (counter_table.hpp)
//   - bump(k) gives the number of calls of bump(k) since the last clear().
//     The reference is a std::map.
//   - clear() forgets all counts: after clear() the table counts as a new
//     table.  One table serves many parents in turn.
//   - The table counts the same with few keys and with many keys.  (The tests
//     use 16 keys as the border of the two classes, but they check only the
//     counts: the representation is not part of the interface.)
//
// id_table (id_table.hpp)
//   - define(id) gives "added" the first time and "duplicate" after that.
//   - unresolved() is the list of the distinct referenced words, in order of
//     first use, less the defined IDs.  Each entry has the line, the column
//     and the path of the first reference.
//   - The path of a reference is made at most one time for each call of
//     refer(), and only when the call has a word that has no entry and no
//     ID.  A word that repeats gives no new entry.
//
// path_builder (path_builder.hpp)
//   - current() is the path of the open elements: /name for the root and
//     /name[position] for the others.  With more than 16 steps, it is the
//     first 8 steps, "/...", and the last 8 steps.  The reference builds the
//     whole path as text and cuts it.
//   - pop() gives the path from before the last push().
//   - child() and attribute() add one step to current().

namespace {

  using xb::validation::detail::counter_table;
  using xb::validation::detail::id_outcome;
  using xb::validation::detail::id_table;
  using xb::validation::detail::path_builder;

  constexpr std::size_t small_key_limit = 16;

} // namespace

TEST_CASE("law: a counter_table counts as a map, also after clear()",
          "[validation][validator][counter_table][law]") {
  CHECK(rc::check("bump equals the reference", [] {
    const auto parents = *rc::gen::inRange<std::size_t>(1, 6);
    counter_table<std::size_t> table;
    bool hash_parent = false;
    bool small_after_hash = false;
    for (std::size_t p = 0; p < parents; ++p) {
      table.clear();
      const auto width = *rc::gen::element<std::size_t>(3, 16, 17, 40);
      const auto length = *rc::gen::inRange<std::size_t>(0, 90);
      std::map<std::size_t, std::size_t> reference;
      for (std::size_t i = 0; i < length; ++i) {
        const auto key = *rc::gen::inRange<std::size_t>(0, width);
        RC_ASSERT(table.bump(key) == ++reference[key]);
      }
      const bool hash_needed = reference.size() > small_key_limit;
      small_after_hash = small_after_hash || (hash_parent && !hash_needed);
      hash_parent = hash_parent || hash_needed;
    }
    RC_CLASSIFY(hash_parent, "a parent had many different keys");
    RC_CLASSIFY(!hash_parent, "no parent had many different keys");
    RC_CLASSIFY(small_after_hash, "a small parent after a large parent");
  }));
}

TEST_CASE("counter_table: clear() gives the table back as a new table",
          "[validation][validator][counter_table]") {
  counter_table<std::string> table;
  for (std::size_t i = 0; i < 40; ++i)
    CHECK(table.bump("k" + std::to_string(i)) == 1);
  table.clear();
  CHECK(table.bump("k0") == 1);
  CHECK(table.bump("k0") == 2);
  CHECK(table.bump("k39") == 1);
}

TEST_CASE("counter_table: many different keys keep their counts",
          "[validation][validator][counter_table][cost]") {
  counter_table<std::size_t> table;
  for (std::size_t i = 0; i < 40000; ++i)
    CHECK(table.bump(i) == 1);
  // The first keys and the last keys keep their counts.
  CHECK(table.bump(0) == 2);
  CHECK(table.bump(39999) == 2);
  CHECK(table.bump(39999) == 3);
}

namespace {

  struct id_step {
    bool define = false;
    char id = 'p';
    std::vector<char> words;
  };

  rc::Gen<id_step>
  gen_id_step() {
    return rc::gen::apply(
        [](bool define, char id, std::vector<char> words) {
          return id_step{define, id, std::move(words)};
        },
        rc::gen::arbitrary<bool>(), rc::gen::inRange<char>('p', 'u'),
        rc::gen::container<std::vector<char>>(
            rc::gen::inRange<char>('p', 'u')));
  }

  // The path that the test gives to the call number `index`.
  std::string
  path_of_call(std::size_t index) {
    return "path" + std::to_string(index);
  }

} // namespace

TEST_CASE("law: an id_table keeps the first place of each missing ID",
          "[validation][validator][id_table][law]") {
  CHECK(rc::check("unresolved equals the reference", [] {
    const auto steps = *rc::gen::container<std::vector<id_step>>(gen_id_step());
    id_table table;
    std::set<char> defined;
    std::set<char> referenced;
    std::string entered; // The words with an entry, in order.
    std::vector<std::size_t> entry_call;
    std::size_t expected_paths = 0;
    std::size_t made_paths = 0;
    for (std::size_t index = 0; index < steps.size(); ++index) {
      const auto& step = steps[index];
      if (step.define) {
        const auto outcome = table.define(std::string(1, step.id));
        const bool first = defined.insert(step.id).second;
        RC_ASSERT(outcome ==
                  (first ? id_outcome::added : id_outcome::duplicate));
      } else {
        std::vector<std::string> words;
        bool new_undefined_word = false;
        for (const char word : step.words) {
          words.emplace_back(1, word);
          const bool new_here = !defined.count(word) && !referenced.count(word);
          if (new_here) {
            new_undefined_word = true;
            referenced.insert(word);
            entered += word;
            entry_call.push_back(index);
          }
          referenced.insert(word);
        }
        expected_paths += new_undefined_word ? 1 : 0;
        table.refer(words, index + 1, 7, [&] {
          ++made_paths;
          return path_of_call(index);
        });
      }
    }
    const auto unresolved = table.unresolved();
    std::size_t at = 0;
    for (std::size_t i = 0; i < entered.size(); ++i) {
      if (!defined.count(entered[i])) {
        RC_ASSERT(at < unresolved.size());
        RC_ASSERT(unresolved[at].id == std::string(1, entered[i]));
        RC_ASSERT(unresolved[at].line == entry_call[i] + 1);
        RC_ASSERT(unresolved[at].column == 7);
        RC_ASSERT(unresolved[at].path == path_of_call(entry_call[i]));
        ++at;
      }
    }
    RC_ASSERT(at == unresolved.size());
    RC_ASSERT(made_paths == expected_paths);
    RC_CLASSIFY(!unresolved.empty(), "some ID is missing");
    RC_CLASSIFY(unresolved.empty() && !entered.empty(),
                "each reference is resolved");
    RC_CLASSIFY(!defined.empty(), "some ID is defined");
  }));
}

TEST_CASE("id_table: many words of one value make one entry and one path",
          "[validation][validator][id_table][cost]") {
  id_table table;
  const std::vector<std::string> words(20000, "w");
  std::size_t made_paths = 0;
  table.refer(words, 3, 5, [&] {
    ++made_paths;
    return std::string("/a/@refs");
  });
  CHECK(made_paths == 1);
  // A second value with the same word makes no entry and no path.
  table.refer(words, 4, 5, [&] {
    ++made_paths;
    return std::string("/b/@refs");
  });
  CHECK(made_paths == 1);
  const auto unresolved = table.unresolved();
  REQUIRE(unresolved.size() == 1);
  CHECK(unresolved[0].line == 3);
  CHECK(unresolved[0].path == "/a/@refs");
}

TEST_CASE("id_table: a reference to a defined ID makes no entry and no path",
          "[validation][validator][id_table]") {
  id_table table;
  CHECK(table.define("x") == id_outcome::added);
  std::size_t made_paths = 0;
  table.refer(std::vector<std::string>{"x"}, 1, 1, [&] {
    ++made_paths;
    return std::string("p");
  });
  CHECK(made_paths == 0);
  CHECK(table.unresolved().empty());
  CHECK(table.define("x") == id_outcome::duplicate);
}

namespace {

  struct path_step {
    std::string uri;
    std::string local;
    std::size_t position = 1;
  };

  std::string
  shown(const path_step& step) {
    return step.uri.empty() ? step.local : '{' + step.uri + '}' + step.local;
  }

  // The whole path of the open elements as text, with no cut.
  std::vector<std::string>
  reference_steps(const std::vector<path_step>& steps) {
    std::vector<std::string> texts;
    for (std::size_t i = 0; i < steps.size(); ++i) {
      texts.push_back('/' + shown(steps[i]) +
                      (i > 0 ? '[' + std::to_string(steps[i].position) + ']'
                             : std::string()));
    }
    return texts;
  }

  std::string
  joined(const std::vector<std::string>& texts, std::size_t from,
         std::size_t to) {
    std::string out;
    for (std::size_t i = from; i < to; ++i)
      out += texts[i];
    return out;
  }

  // The path with at most 16 steps: the first 8, "/...", the last 8.
  std::string
  reference_path(const std::vector<path_step>& steps) {
    const auto texts = reference_steps(steps);
    if (texts.size() <= 16) {
      return joined(texts, 0, texts.size());
    } else {
      return joined(texts, 0, 8) + "/..." +
             joined(texts, texts.size() - 8, texts.size());
    }
  }

  rc::Gen<path_step>
  gen_path_step() {
    return rc::gen::apply(
        [](std::string uri, std::string local, std::size_t position) {
          return path_step{std::move(uri), std::move(local), position};
        },
        rc::gen::element<std::string>("", "", "urn:a"),
        rc::gen::element<std::string>("a", "bb", "c1"),
        rc::gen::inRange<std::size_t>(1, 30));
  }

  xb::qname
  name_of(const path_step& step) {
    return xb::qname(step.uri, step.local);
  }

} // namespace

TEST_CASE("law: a path_builder gives the path of the reference",
          "[validation][validator][path_builder][law]") {
  CHECK(rc::check("current equals the reference", [] {
    const auto depth = *rc::gen::inRange<std::size_t>(1, 60);
    std::vector<path_step> steps;
    path_builder path;
    for (std::size_t i = 0; i < depth; ++i) {
      steps.push_back(*gen_path_step());
      path.push(name_of(steps.back()), steps.back().position);
      RC_ASSERT(path.current() == reference_path(steps));
    }
    const auto extra = *gen_path_step();
    RC_ASSERT(path.child(name_of(extra), extra.position) ==
              reference_path(steps) + "/" + shown(extra) + "[" +
                  std::to_string(extra.position) + "]");
    RC_ASSERT(path.attribute(name_of(extra)) ==
              reference_path(steps) + "/@" + shown(extra));
    RC_CLASSIFY(depth <= 16, "the path is whole");
    RC_CLASSIFY(depth > 16, "the path is cut");
    // pop() gives back the path from before each push().
    while (!steps.empty()) {
      steps.pop_back();
      path.pop();
      RC_ASSERT(path.current() == reference_path(steps));
    }
  }));
}

TEST_CASE("law: a path_builder follows any sequence of push and pop",
          "[validation][validator][path_builder][law]") {
  // The model is a std::vector of steps.  After each operation, the builder
  // and the model give the same current(), child() and attribute().  The
  // builder reuses its steps, so a push after a pop must not show an old
  // step.
  CHECK(rc::check("a builder equals the model after each step", [] {
    const auto operations = *rc::gen::container<std::vector<bool>>(
        rc::gen::weightedElement<bool>({{2, true}, {1, false}}));
    std::vector<path_step> steps;
    path_builder path;
    std::size_t pops_after_push = 0;
    std::size_t pops_to_empty = 0;
    std::size_t cut_paths = 0;
    const auto check_now = [&] {
      const auto probe = *gen_path_step();
      RC_ASSERT(path.current() == reference_path(steps));
      RC_ASSERT(path.attribute(name_of(probe)) ==
                reference_path(steps) + "/@" + shown(probe));
      const auto expected_child =
          steps.empty() ? "/" + shown(probe)
                        : reference_path(steps) + "/" + shown(probe) + "[" +
                              std::to_string(probe.position) + "]";
      RC_ASSERT(path.child(name_of(probe), probe.position) == expected_child);
    };
    check_now();
    for (const bool push : operations) {
      if (push) {
        steps.push_back(*gen_path_step());
        path.push(name_of(steps.back()), steps.back().position);
      } else if (!steps.empty()) {
        steps.pop_back();
        path.pop();
        ++pops_after_push;
        pops_to_empty += steps.empty() ? 1 : 0;
      }
      cut_paths += steps.size() > 16 ? 1 : 0;
      check_now();
    }
    RC_CLASSIFY(operations.empty(), "no operation");
    RC_CLASSIFY(pops_after_push > 0, "a pop of an open element");
    RC_CLASSIFY(pops_to_empty > 0, "the builder became empty again");
    RC_CLASSIFY(cut_paths > 0, "a path was cut");
  }));
}

TEST_CASE("path_builder: an empty builder has the root as the only child step",
          "[validation][validator][path_builder]") {
  const path_builder path;
  CHECK(path.current().empty());
  CHECK(path.child(xb::qname("", "root"), 1) == "/root");
  CHECK(path.child(xb::qname("urn:a", "root"), 7) == "/{urn:a}root");
  CHECK(path.attribute(xb::qname("", "id")) == "/@id");
  CHECK(path.attribute(xb::qname("urn:a", "id")) == "/@{urn:a}id");
}

TEST_CASE("path_builder: the size of a path does not depend on the depth",
          "[validation][validator][path_builder][cost]") {
  path_builder path;
  for (std::size_t i = 0; i < 100000; ++i)
    path.push(xb::qname("", "a"), 1);
  CHECK(path.current().size() ==
        reference_path(std::vector<path_step>(100000, path_step{"", "a", 1}))
            .size());
  CHECK(path.current().size() < 100);
}

TEST_CASE(
    "validator: parsed wildcard exclusions constrain children and attributes",
    "[validation][validator]") {
  const auto g = compile_body(R"(<xs:element name="r" xmlns:p="urn:p">
    <xs:complexType><xs:sequence>
    <xs:any notNamespace="##local urn:no" notQName="p:no" processContents="skip"/>
    </xs:sequence><xs:anyAttribute notQName="p:no" processContents="skip"/>
    </xs:complexType></xs:element>)");
  CHECK(errors_with(g, "<r xmlns:x='urn:p' x:ok='1'><x:ok/></r>").empty());
  for (const auto* doc : {"<r><a/></r>", "<r><a xmlns='urn:no'/></r>",
                          "<r xmlns:x='urn:p'><x:no/></r>",
                          "<r xmlns:x='urn:p' x:no='1'><x:ok/></r>"})
    CHECK_FALSE(errors_with(g, doc).empty());
}

TEST_CASE("validator: explicitTimezone distinguishes absent and zero offsets",
          "[validation][validator]") {
  for (const std::string rule : {"required", "prohibited", "optional"}) {
    const auto g = compile_body(
        "<xs:element name='d'><xs:simpleType><xs:restriction base='xs:date'>"
        "<xs:explicitTimezone value='" +
        rule + "'/></xs:restriction></xs:simpleType></xs:element>");
    for (const std::string zone : {"", "Z", "+00:00", "-04:30"}) {
      const auto xml = "<d>2000-01-01" + zone + "</d>";
      CHECK(errors_with(g, xml).empty() ==
            (rule == "optional" || (zone.empty() == (rule == "prohibited"))));
    }
  }
}

TEST_CASE("xsi:type cannot select a synthetic anonymous type name",
          "[validation][validator][anonymous]") {
  const auto g = compile_body(R"(
    <xs:element name="a"><xs:complexType/></xs:element>
    <xs:element name="b"><xs:simpleType><xs:restriction base="xs:string"/></xs:simpleType></xs:element>
    <xs:complexType name="c_type"/>
    <xs:element name="c" type="c_type"/>)");
  for (const std::string name : {"a", "b", "c"}) {
    CHECK(errors_with(g, "<" + name + "/>").empty());
    const auto errors = errors_with(
        g, "<" + name +
               " xmlns:i='http://www.w3.org/2001/XMLSchema-instance' i:type='" +
               name + "_type'/>");
    if (name == "c")
      CHECK(errors.empty());
    else
      CHECK(one_error(errors, "is not defined"));
  }
}

TEST_CASE("a value observer sees schema defaults and ignores indentation",
          "[validation][observer]") {
  const auto g = compile_body(R"(
    <xs:element name="root"><xs:complexType><xs:sequence>
      <xs:element name="n" type="xs:QName" xmlns:t="urn:decl" default="t:v"/>
    </xs:sequence><xs:attribute name="a" type="xs:int"/></xs:complexType></xs:element>)");
  throw_on_first_error errors;
  std::vector<std::string> seen;
  validator checker(g, errors,
                    [&](const auto& type, const xb::qname* attr,
                        std::string_view value, const auto& resolve) {
                      if (attr)
                        CHECK(type.same_value(value, "1"));
                      else
                        CHECK(resolve("t") == "urn:decl");
                      seen.emplace_back(value);
                    });
  xb::expat_reader reader("<root a='01'>  <n xmlns:t='urn:other'/></root>");
  while (reader.read()) {
    checker.on_event(reader);
    if (reader.node_type() == xb::xml_node_type::characters)
      CHECK(checker.element_only());
  }
  checker.on_end_of_document();
  CHECK(seen == std::vector<std::string>{"01", "t:v"});
}
