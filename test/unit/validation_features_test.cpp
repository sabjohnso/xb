// Tests for the schema features that the validator checks in phase 4:
// xsi:type, xsi:nil, abstract elements and types, substitution groups,
// element and attribute wildcards, open content, and conditional type
// assignment.
//
// Laws (the property tests check them):
//   - A document that uses the type T_j of an extension chain T_0 .. T_n
//     through xsi:type, for an element of the declared type T_k, is valid
//     exactly when j >= k.  (A type is valid for xsi:type exactly when it
//     derives from the declared type.)
//   - In a substitution group, the document with the member m_i in place of
//     the head is valid exactly when m_i is not abstract and the text of the
//     document is valid for the type of m_i.
//   - An enumerated element wildcard, and an enumerated attribute wildcard,
//     accept a name exactly when the namespace of the name is in the list.
//     The tokens ##targetNamespace and ##local stand for their namespaces.
//   - Open content in the mode interleave accepts foreign elements at each
//     position.  In the mode suffix, it accepts them only after the
//     elements of the content model.
//   - The conditional type assignment selects the type of the first
//     alternative whose test is true.  The default alternative, or the
//     declared type, is the type when no test is true.
//   - parse_cta_test reads exactly the tests of the form
//     @name = 'value' and @name != 'value' (with either quote mark, and
//     with any white space around the tokens).
//   - cta_condition::holds(v) is false for an absent attribute (both forms),
//     and for a present attribute it is the comparison of the string v with
//     the value of the test.  The validator selects the type as holds()
//     says.
//   - An element goes to the open content only when the content model has no
//     leaf for it.  An element declaration wins over a wildcard, and the
//     content model follows the chosen leaf only.
//   - An xs:all that extends an xs:all is one all group.
//   - xsi:nil is an error for an element that is not nillable, also with
//     the value false.
//   - A fixed value on an element with mixed content is checked.

#include "../../src/lib/cta_test.hpp"
#include "../../src/lib/validation/type_derivation.hpp"

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/simple_type_checker.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/validation/validator.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

using xb::validation::collect_errors;
using xb::validation::grammar;
using xb::validation::validate;
using xb::validation::validation_error;

namespace {

  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=100", /*overwrite=*/0);
    return true;
  }();

  // -- Helpers ------------------------------------------------------------

  const std::string xs_uri = "http://www.w3.org/2001/XMLSchema";
  // The namespace declarations that a document needs for xsi: and xs:.
  const std::string xsi_decl =
      " xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
      " xmlns:xs=\"http://www.w3.org/2001/XMLSchema\"";
  const std::string xsi_type_path =
      "{http://www.w3.org/2001/XMLSchema-instance}type";
  const std::string tns_attributes = R"(targetNamespace="urn:t" xmlns="urn:t")";

  std::string
  schema_text(const std::string& body, const std::string& attributes = "") {
    return "<xs:schema xmlns:xs=\"" + xs_uri + "\" " + attributes + ">" + body +
           "</xs:schema>";
  }

  xb::schema_set
  parse_unresolved_set(const std::string& xsd) {
    xb::expat_reader reader(xsd);
    xb::schema_parser parser;
    xb::schema_set set;
    set.add(parser.parse(reader));
    return set;
  }

  xb::schema_set
  parse_set(const std::string& xsd) {
    auto set = parse_unresolved_set(xsd);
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

  std::vector<validation_error>
  check(const std::string& body, const std::string& xml) {
    return errors_with(compile_body(body), xml);
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

  bool
  one_error(const std::vector<validation_error>& errors,
            const std::string& part) {
    return errors.size() == 1 && contains(errors[0].message, part);
  }

  // True when the first error holds `part` (more errors can follow: an
  // unexpected element leaves its parent incomplete).
  bool
  first_error(const std::vector<validation_error>& errors,
              const std::string& part) {
    return !errors.empty() && contains(errors[0].message, part);
  }

  std::string
  dump(const std::vector<validation_error>& errors) {
    std::string out;
    for (const auto& e : errors) {
      out += e.path + ' ' + e.message + '\n';
    }
    return out;
  }

  // The message of the exception that compile() throws, or "".
  std::string
  compile_message(const std::string& body) {
    try {
      (void)compile_body(body);
      return "";
    } catch (const std::invalid_argument& e) { return e.what(); }
  }

  std::string
  in_attribute(std::string text) {
    for (std::size_t at = text.find('<'); at != std::string::npos;
         at = text.find('<', at + 4)) {
      text.replace(at, 1, "&lt;");
    }
    return text;
  }

} // namespace

// -- xsi:type -------------------------------------------------------------

namespace {

  const std::string derived_types = R"(
    <xs:complexType name="Base">
      <xs:sequence><xs:element name="id" type="xs:int"/></xs:sequence>
      <xs:attribute name="k" type="xs:int"/>
    </xs:complexType>
    <xs:complexType name="Ext">
      <xs:complexContent><xs:extension base="Base">
        <xs:sequence><xs:element name="extra" type="xs:string"/></xs:sequence>
        <xs:attribute name="req" type="xs:int" use="required"/>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="Ext2">
      <xs:complexContent><xs:extension base="Ext">
        <xs:sequence><xs:element name="more" type="xs:int"/></xs:sequence>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="Other">
      <xs:sequence><xs:element name="id" type="xs:string"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="Wide">
      <xs:sequence>
        <xs:element name="a" type="xs:int"/>
        <xs:element name="b" type="xs:int" minOccurs="0"/>
      </xs:sequence>
    </xs:complexType>
    <xs:complexType name="Narrow">
      <xs:complexContent><xs:restriction base="Wide">
        <xs:sequence><xs:element name="a" type="xs:int"/></xs:sequence>
      </xs:restriction></xs:complexContent>
    </xs:complexType>
    <xs:element name="item" type="Base"/>
    <xs:element name="w" type="Wide"/>
    <xs:element name="any" type="xs:anyType"/>)";

  std::vector<validation_error>
  item(const std::string& attributes, const std::string& content) {
    return check(derived_types, "<item" + xsi_decl + " " + attributes + ">" +
                                    content + "</item>");
  }

} // namespace

TEST_CASE("xsi:type: an extension type adds its content and attributes",
          "[validation][features][xsi_type]") {
  CHECK(
      item("xsi:type=\"Ext\" req=\"1\"", "<id>1</id><extra>x</extra>").empty());
  CHECK(item("xsi:type=\"Ext2\" req=\"1\"",
             "<id>1</id><extra>x</extra><more>2</more>")
            .empty());
  CHECK(one_error(item("xsi:type=\"Ext\" req=\"1\"", "<id>1</id>"),
                  "incomplete"));
  CHECK(one_error(item("xsi:type=\"Ext\"", "<id>1</id><extra>x</extra>"),
                  "Missing required attribute req"));
  CHECK(one_error(item("", "<id>1</id><extra>x</extra>"), "Unexpected"));
}

TEST_CASE("xsi:type: a restriction type uses its own content",
          "[validation][features][xsi_type]") {
  const std::string head = "<w" + xsi_decl;
  CHECK(check(derived_types, head + "><a>1</a><b>2</b></w>").empty());
  CHECK(
      check(derived_types, head + " xsi:type=\"Narrow\"><a>1</a></w>").empty());
  CHECK(one_error(
      check(derived_types, head + " xsi:type=\"Narrow\"><a>1</a><b>2</b></w>"),
      "Unexpected element b"));
}

TEST_CASE("xsi:type: the declared type itself is valid",
          "[validation][features][xsi_type]") {
  CHECK(item("xsi:type=\"Base\"", "<id>1</id>").empty());
}

TEST_CASE("xsi:type: a type that does not derive from the declared type is "
          "an error",
          "[validation][features][xsi_type]") {
  const auto errors = item("xsi:type=\"Other\"", "<id>x</id>");
  REQUIRE(one_error(errors, "not derived"));
  CHECK(errors[0].path == "/item/@" + xsi_type_path);
  CHECK(one_error(item("xsi:type=\"Narrow\"", "<id>1</id>"), "not derived"));
  CHECK(one_error(item("xsi:type=\"xs:int\"", "1"), "not derived"));
}

TEST_CASE("xsi:type: a type that is not defined is an error, and the "
          "subtree is skipped",
          "[validation][features][xsi_type]") {
  const auto errors = item("xsi:type=\"Nope\"", "<zzz><yyy/></zzz>");
  REQUIRE(one_error(errors, "not defined"));
  CHECK(errors[0].path == "/item/@" + xsi_type_path);
}

TEST_CASE("xsi:type: a prefix that is not bound is an error",
          "[validation][features][xsi_type]") {
  CHECK(one_error(item("xsi:type=\"p:Ext\"", ""), "prefix"));
}

TEST_CASE("xsi:type: a value that is not a QName is an error",
          "[validation][features][xsi_type]") {
  CHECK(one_error(item("xsi:type=\"a b\"", ""), "not a QName"));
  CHECK(one_error(item("xsi:type=\":Ext\"", ""), "not a QName"));
  CHECK(one_error(item("xsi:type=\"p:\"", ""), "not a QName"));
  CHECK(one_error(item("xsi:type=\"a:b:c\"", ""), "not a QName"));
  CHECK(one_error(item("xsi:type=\"\"", ""), "not a QName"));
}

TEST_CASE("xsi:type: white space around the QName is no problem",
          "[validation][features][xsi_type]") {
  CHECK(item("xsi:type=\"  Ext\n\" req=\"1\"", "<id>1</id><extra>x</extra>")
            .empty());
}

TEST_CASE("xsi:type: xs:anyType as the declared type accepts every type",
          "[validation][features][xsi_type]") {
  CHECK(check(derived_types,
              "<any" + xsi_decl + " xsi:type=\"Base\"><id>1</id></any>")
            .empty());
  CHECK(check(derived_types, "<any" + xsi_decl + " xsi:type=\"xs:int\">5</any>")
            .empty());
  CHECK(one_error(
      check(derived_types, "<any" + xsi_decl + " xsi:type=\"xs:int\">x</any>"),
      "Invalid value"));
}

TEST_CASE("xsi:type: the prefix of a type name resolves with the namespaces "
          "of the element",
          "[validation][features][xsi_type]") {
  const std::string body = R"(
    <xs:complexType name="B"><xs:sequence/></xs:complexType>
    <xs:complexType name="D">
      <xs:complexContent><xs:extension base="B">
        <xs:sequence><xs:element name="x" type="xs:int"/></xs:sequence>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:element name="e" type="B"/>)";
  // The documents put the local element x in urn:t, so the schema must say
  // that local elements are qualified (the XSD default is unqualified).
  const auto g =
      compile_body(body, tns_attributes + R"( elementFormDefault="qualified")");
  const std::string prefixed = "<t:e xmlns:t=\"urn:t\"" + xsi_decl;
  CHECK(errors_with(g, prefixed + " xsi:type=\"t:D\"><t:x>1</t:x></t:e>")
            .empty());
  CHECK(errors_with(g, "<e xmlns=\"urn:t\"" + xsi_decl +
                           " xsi:type=\"D\"><x>1</x></e>")
            .empty());
  // Without a default namespace, D has no namespace, and it is not defined.
  CHECK(
      one_error(errors_with(g, prefixed + " xsi:type=\"D\"/>"), "not defined"));
}

TEST_CASE("xsi:type: an abstract complex type is valid only through "
          "xsi:type to a type that is not abstract",
          "[validation][features][xsi_type][abstract]") {
  const std::string body = R"(
    <xs:complexType name="Shape" abstract="true">
      <xs:sequence><xs:element name="name" type="xs:string"/></xs:sequence>
    </xs:complexType>
    <xs:complexType name="Circle">
      <xs:complexContent><xs:extension base="Shape">
        <xs:sequence><xs:element name="r" type="xs:int"/></xs:sequence>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="Solid" abstract="true">
      <xs:complexContent><xs:extension base="Shape"/></xs:complexContent>
    </xs:complexType>
    <xs:element name="shape" type="Shape"/>)";
  const std::string head = "<shape" + xsi_decl;
  CHECK(one_error(check(body, "<shape><name>n</name></shape>"), "abstract"));
  CHECK(
      check(body, head + " xsi:type=\"Circle\"><name>n</name><r>1</r></shape>")
          .empty());
  CHECK(one_error(
      check(body, head + " xsi:type=\"Solid\"><name>n</name></shape>"),
      "abstract"));
  CHECK(one_error(
      check(body, head + " xsi:type=\"Shape\"><name>n</name></shape>"),
      "abstract"));
}

TEST_CASE("xsi:type: simple types need the derivation too",
          "[validation][features][xsi_type]") {
  const std::string body = R"(
    <xs:simpleType name="Small">
      <xs:restriction base="xs:int"><xs:maxInclusive value="9"/></xs:restriction>
    </xs:simpleType>
    <xs:simpleType name="Either">
      <xs:union memberTypes="xs:int xs:boolean"/>
    </xs:simpleType>
    <xs:element name="n" type="xs:int"/>
    <xs:element name="e" type="Either"/>
    <xs:element name="s" type="xs:string"/>)";
  const std::string xsi = xsi_decl;
  CHECK(check(body, "<n" + xsi + " xsi:type=\"Small\">5</n>").empty());
  CHECK(one_error(check(body, "<n" + xsi + " xsi:type=\"Small\">50</n>"),
                  "Invalid value"));
  CHECK(check(body, "<e" + xsi + " xsi:type=\"xs:boolean\">true</e>").empty());
  CHECK(check(body, "<e" + xsi + " xsi:type=\"xs:int\">3</e>").empty());
  CHECK(one_error(check(body, "<e" + xsi + " xsi:type=\"xs:string\">a</e>"),
                  "not derived"));
  CHECK(check(body, "<s" + xsi + " xsi:type=\"xs:token\">a</s>").empty());
  CHECK(one_error(check(body, "<s" + xsi + " xsi:type=\"Small\">1</s>"),
                  "not derived"));
}

namespace {

  struct built_in_pair {
    const char* derived;
    const char* base;
    const char* text; // valid for both
  };

  const std::vector<built_in_pair> built_in_pairs = {
      {"normalizedString", "string", "a"},
      {"token", "string", "a"},
      {"token", "normalizedString", "a"},
      {"language", "token", "en"},
      {"Name", "token", "a"},
      {"NCName", "Name", "a"},
      {"ID", "NCName", "a"},
      {"ENTITY", "NCName", "a"},
      {"NMTOKEN", "token", "a"},
      {"integer", "decimal", "1"},
      {"long", "integer", "1"},
      {"int", "long", "1"},
      {"short", "int", "1"},
      {"byte", "short", "1"},
      {"byte", "decimal", "1"},
      {"nonNegativeInteger", "integer", "1"},
      {"positiveInteger", "nonNegativeInteger", "1"},
      {"unsignedLong", "nonNegativeInteger", "1"},
      {"unsignedInt", "unsignedLong", "1"},
      {"unsignedShort", "unsignedInt", "1"},
      {"unsignedByte", "unsignedShort", "1"},
      {"nonPositiveInteger", "integer", "0"},
      {"negativeInteger", "nonPositiveInteger", "-1"},
      {"dayTimeDuration", "duration", "P1D"},
      {"yearMonthDuration", "duration", "P1M"},
      {"dateTimeStamp", "dateTime", "2020-01-01T00:00:00Z"},
      {"boolean", "anyAtomicType", "true"},
      {"NMTOKENS", "anySimpleType", "a b"},
      {"gYear", "anySimpleType", "2020"},
      {"string", "anySimpleType", "a"},
      {"string", "anyType", "a"},
  };

  std::vector<validation_error>
  built_in_check(const char* base, const char* derived, const char* text) {
    // schema_set::resolve does not know some of the built-in types, so the
    // set stays unresolved.  The grammar does not need the resolution.
    const std::string body =
        std::string(R"(<xs:element name="e" type="xs:)") + base + "\"/>";
    const auto g = grammar::compile(parse_unresolved_set(schema_text(body)));
    return errors_with(g, std::string("<e") + xsi_decl + " xsi:type=\"xs:" +
                              derived + "\">" + text + "</e>");
  }

} // namespace

TEST_CASE("xsi:type: the built-in types derive as XSD says",
          "[validation][features][xsi_type]") {
  for (const auto& pair : built_in_pairs) {
    const auto errors = built_in_check(pair.base, pair.derived, pair.text);
    INFO(pair.derived << " from " << pair.base << "\n" << dump(errors));
    CHECK(errors.empty());
  }
}

TEST_CASE("xsi:type: a built-in type does not derive from its own "
          "descendant",
          "[validation][features][xsi_type]") {
  for (const auto& pair : built_in_pairs) {
    const auto errors = built_in_check(pair.derived, pair.base, pair.text);
    INFO(pair.base << " from " << pair.derived << "\n" << dump(errors));
    CHECK(std::any_of(errors.begin(), errors.end(), [](const auto& e) {
      return contains(e.message, "not derived");
    }));
  }
}

TEST_CASE("xsi:type: the table of built-in types holds the types of XSD 1.1",
          "[validation][features][xsi_type]") {
  const std::vector<std::string> required = {"anySimpleType",
                                             "anyAtomicType",
                                             "string",
                                             "boolean",
                                             "decimal",
                                             "float",
                                             "double",
                                             "duration",
                                             "dateTime",
                                             "time",
                                             "date",
                                             "gYearMonth",
                                             "gYear",
                                             "gMonthDay",
                                             "gDay",
                                             "gMonth",
                                             "hexBinary",
                                             "base64Binary",
                                             "anyURI",
                                             "QName",
                                             "NOTATION",
                                             "normalizedString",
                                             "token",
                                             "language",
                                             "NMTOKEN",
                                             "NMTOKENS",
                                             "Name",
                                             "NCName",
                                             "ID",
                                             "IDREF",
                                             "IDREFS",
                                             "ENTITY",
                                             "ENTITIES",
                                             "integer",
                                             "nonPositiveInteger",
                                             "negativeInteger",
                                             "long",
                                             "int",
                                             "short",
                                             "byte",
                                             "nonNegativeInteger",
                                             "unsignedLong",
                                             "unsignedInt",
                                             "unsignedShort",
                                             "unsignedByte",
                                             "positiveInteger",
                                             "yearMonthDuration",
                                             "dayTimeDuration",
                                             "dateTimeStamp"};
  const auto& names = xb::validation::detail::built_in_type_names();
  for (const auto& local : required) {
    INFO(local);
    CHECK(std::find(names.begin(), names.end(), xb::qname(xs_uri, local)) !=
          names.end());
  }
  CHECK(names.size() == required.size());
  for (const auto& name : names) {
    INFO(name.local_name());
    CHECK(xb::validation::is_builtin_simple_type(name));
  }
}

TEST_CASE("law: a type of an extension chain is valid for xsi:type exactly "
          "when it derives from the declared type",
          "[validation][features][xsi_type][law]") {
  CHECK(rc::check("derivation along a chain", [] {
    const auto length = *rc::gen::inRange<std::size_t>(1, 6);
    const auto declared = *rc::gen::inRange<std::size_t>(0, length);
    const auto used = *rc::gen::inRange<std::size_t>(0, length);
    std::string body =
        R"(<xs:complexType name="T0"><xs:sequence>
             <xs:element name="e0" type="xs:int"/></xs:sequence>
           </xs:complexType>)";
    for (std::size_t i = 1; i < length; ++i) {
      const auto n = std::to_string(i);
      body += "<xs:complexType name=\"T" + n +
              "\"><xs:complexContent><xs:extension base=\"T" +
              std::to_string(i - 1) + "\"><xs:sequence><xs:element name=\"e" +
              n +
              "\" type=\"xs:int\"/></xs:sequence></xs:extension>"
              "</xs:complexContent></xs:complexType>";
    }
    body +=
        "<xs:element name=\"r\" type=\"T" + std::to_string(declared) + "\"/>";
    std::string xml =
        "<r" + xsi_decl + " xsi:type=\"T" + std::to_string(used) + "\">";
    for (std::size_t i = 0; i <= used; ++i) {
      xml += "<e" + std::to_string(i) + ">1</e" + std::to_string(i) + ">";
    }
    xml += "</r>";
    const auto errors = check(body, xml);
    RC_LOG() << xml << '\n' << dump(errors);
    RC_ASSERT(errors.empty() == (used >= declared));
  }));
}

// -- xsi:nil --------------------------------------------------------------

namespace {

  const std::string nil_schema = R"(
    <xs:complexType name="C">
      <xs:sequence><xs:element name="x" type="xs:int"/></xs:sequence>
      <xs:attribute name="req" type="xs:int" use="required"/>
    </xs:complexType>
    <xs:element name="n" type="xs:int" nillable="true"/>
    <xs:element name="c" type="C" nillable="true"/>
    <xs:element name="f" type="xs:int" nillable="true" fixed="5"/>
    <xs:element name="d" type="xs:int" nillable="true" default="5"/>
    <xs:element name="b" type="xs:string"/>)";

  std::vector<validation_error>
  nil(const std::string& name, const std::string& attributes,
      const std::string& content) {
    return check(nil_schema, "<" + name + xsi_decl + " " + attributes + ">" +
                                 content + "</" + name + ">");
  }

} // namespace

TEST_CASE("xsi:nil: a nillable element with no content is valid",
          "[validation][features][nil]") {
  CHECK(nil("n", "xsi:nil=\"true\"", "").empty());
  CHECK(nil("n", "xsi:nil=\"1\"", "").empty());
  CHECK(nil("n", "xsi:nil=\"true\"", " \n ").empty());
  CHECK(nil("c", "xsi:nil=\"true\" req=\"1\"", "").empty());
  CHECK(nil("d", "xsi:nil=\"true\"", "").empty());
}

TEST_CASE("xsi:nil: children and text are errors",
          "[validation][features][nil]") {
  CHECK(one_error(nil("n", "xsi:nil=\"true\"", "5"), "nil"));
  CHECK(one_error(nil("c", "xsi:nil=\"true\" req=\"1\"", "<x>1</x>"), "nil"));
}

TEST_CASE("xsi:nil: an element that is not nillable is an error",
          "[validation][features][nil]") {
  const auto errors = nil("b", "xsi:nil=\"true\"", "");
  REQUIRE(one_error(errors, "not nillable"));
  CHECK(errors[0].path.find("nil") != std::string::npos);
}

TEST_CASE("xsi:nil: a fixed value together with nil is an error",
          "[validation][features][nil]") {
  CHECK(one_error(nil("f", "xsi:nil=\"true\"", ""), "fixed"));
  CHECK(nil("f", "xsi:nil=\"false\"", "5").empty());
}

TEST_CASE("xsi:nil: false means the content is checked as usual",
          "[validation][features][nil]") {
  CHECK(nil("n", "xsi:nil=\"false\"", "5").empty());
  CHECK(nil("n", "xsi:nil=\"0\"", "5").empty());
  CHECK(one_error(nil("n", "xsi:nil=\"false\"", "x"), "Invalid value"));
  CHECK(one_error(nil("n", "xsi:nil=\"maybe\"", "5"), "boolean"));
}

TEST_CASE("xsi:nil: the attributes of a nil element are still checked",
          "[validation][features][nil]") {
  CHECK(one_error(nil("c", "xsi:nil=\"true\"", ""), "Missing required"));
}

TEST_CASE("xsi:nil: it works together with xsi:type",
          "[validation][features][nil][xsi_type]") {
  const std::string body = R"(
    <xs:complexType name="B"><xs:sequence/></xs:complexType>
    <xs:complexType name="D">
      <xs:complexContent><xs:extension base="B">
        <xs:sequence><xs:element name="x" type="xs:int"/></xs:sequence>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:element name="e" type="B" nillable="true"/>)";
  CHECK(check(body, "<e" + xsi_decl + " xsi:type=\"D\" xsi:nil=\"true\"/>")
            .empty());
}

// -- Abstract elements and substitution groups ----------------------------

TEST_CASE("substitution: an abstract head is replaced by a member",
          "[validation][features][substitution]") {
  const std::string body = R"(
    <xs:element name="head" type="xs:decimal" abstract="true"/>
    <xs:element name="m1" type="xs:int" substitutionGroup="head"/>
    <xs:element name="m2" type="xs:short" substitutionGroup="m1"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element ref="head"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(first_error(check(body, "<a><head>x</head></a>"), "Unexpected"));
  CHECK(check(body, "<a><m1>1</m1></a>").empty());
  CHECK(one_error(check(body, "<a><m1>x</m1></a>"), "Invalid value"));
  // m2 is a member of m1 and so of head.  Its own type is xs:short.
  CHECK(check(body, "<a><m2>2</m2></a>").empty());
}

TEST_CASE("substitution: an abstract member is not accepted, its members "
          "are",
          "[validation][features][substitution]") {
  const std::string body = R"(
    <xs:element name="head" type="xs:string"/>
    <xs:element name="mid" type="xs:string" abstract="true"
                substitutionGroup="head"/>
    <xs:element name="leaf" type="xs:string" substitutionGroup="mid"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element ref="head" maxOccurs="unbounded"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK(check(body, "<a><head>x</head><leaf>y</leaf></a>").empty());
  CHECK_FALSE(check(body, "<a><mid>x</mid></a>").empty());
}

TEST_CASE("substitution: a member of a group does not stand for an element "
          "outside the group",
          "[validation][features][substitution]") {
  const std::string body = R"(
    <xs:element name="head" type="xs:string"/>
    <xs:element name="m" type="xs:string" substitutionGroup="head"/>
    <xs:element name="other" type="xs:string"/>
    <xs:element name="a">
      <xs:complexType><xs:sequence>
        <xs:element ref="head"/>
      </xs:sequence></xs:complexType>
    </xs:element>)";
  CHECK_FALSE(check(body, "<a><other>x</other></a>").empty());
}

namespace {

  // A document with the member `used` of a substitution chain, whose head
  // is m0.  `types[i]` is the type of the member m<i>.
  std::string
  substitution_chain_body(const std::vector<std::string>& types,
                          const std::vector<int>& abstracts) {
    std::string body;
    for (std::size_t i = 0; i < types.size(); ++i) {
      const auto n = std::to_string(i);
      body += "<xs:element name=\"m" + n + "\" type=\"" + types[i] + "\"" +
              (abstracts[i] != 0 ? " abstract=\"true\"" : "") +
              (i > 0 ? " substitutionGroup=\"m" + std::to_string(i - 1) + "\""
                     : "") +
              "/>";
    }
    return body + R"(<xs:element name="a"><xs:complexType><xs:sequence>
                 <xs:element ref="m0"/></xs:sequence></xs:complexType>
               </xs:element>)";
  }

  std::string
  member_document(std::size_t used, const std::string& text) {
    const auto name = "m" + std::to_string(used);
    return "<a><" + name + ">" + text + "</" + name + "></a>";
  }

} // namespace

TEST_CASE("law: a substitution chain accepts the members that are not "
          "abstract",
          "[validation][features][substitution][law]") {
  CHECK(rc::check("a substitution chain with one type", [] {
    const auto length = *rc::gen::inRange<std::size_t>(1, 6);
    const auto abstracts =
        *rc::gen::container<std::vector<int>>(length, rc::gen::inRange(0, 2));
    const auto used = *rc::gen::inRange<std::size_t>(0, length);
    const auto body = substitution_chain_body(
        std::vector<std::string>(length, "xs:string"), abstracts);
    const auto errors = check(body, member_document(used, "x"));
    RC_LOG() << dump(errors);
    RC_ASSERT(errors.empty() == (abstracts[used] == 0));
  }));
}

TEST_CASE("law: a member of a substitution chain has its own type, a "
          "restriction of the type of the head",
          "[validation][features][substitution][law]") {
  // The type T<i> restricts T<i-1> with the upper bound 100 - 10 * i.
  CHECK(rc::check("a substitution chain of restrictions", [] {
    const auto length = *rc::gen::inRange<std::size_t>(1, 6);
    const auto used = *rc::gen::inRange<std::size_t>(0, length);
    const auto value = *rc::gen::inRange(0, 121);
    std::string types_text =
        R"(<xs:simpleType name="T0"><xs:restriction base="xs:integer">
             <xs:maxInclusive value="100"/></xs:restriction></xs:simpleType>)";
    std::vector<std::string> types{"T0"};
    for (std::size_t i = 1; i < length; ++i) {
      const auto n = std::to_string(i);
      types_text += "<xs:simpleType name=\"T" + n +
                    "\"><xs:restriction base=\"T" + std::to_string(i - 1) +
                    "\"><xs:maxInclusive value=\"" +
                    std::to_string(100 - 10 * int(i)) +
                    "\"/></xs:restriction></xs:simpleType>";
      types.push_back("T" + n);
    }
    const auto body = types_text + substitution_chain_body(
                                       types, std::vector<int>(length, 0));
    const auto errors =
        check(body, member_document(used, std::to_string(value)));
    RC_LOG() << dump(errors);
    RC_ASSERT(errors.empty() == (value <= 100 - 10 * int(used)));
  }));
}

// -- Element wildcards ----------------------------------------------------

namespace {

  std::string
  wildcard_schema(const std::string& any_attributes) {
    return R"(<xs:element name="a"><xs:complexType><xs:sequence>
                <xs:any )" +
           any_attributes + R"( minOccurs="0" maxOccurs="unbounded"/>
              </xs:sequence></xs:complexType></xs:element>
              <xs:element name="known" type="xs:int"/>)";
  }

  // The children by namespace: o is urn:o, t is the target namespace, z is
  // urn:z, and l has no namespace.
  std::string
  child(char ns) {
    switch (ns) {
      case 'o':
        return "<o:x/>";
      case 't':
        return "<t:x/>";
      case 'z':
        return "<z:x/>";
      default:
        return "<x xmlns=\"\"/>";
    }
  }

  std::string
  document(const std::string& children) {
    return "<a xmlns=\"urn:t\" xmlns:t=\"urn:t\" xmlns:o=\"urn:o\" "
           "xmlns:z=\"urn:z\">" +
           children + "</a>";
  }

  grammar
  wildcard_grammar(const std::string& any_attributes) {
    return compile_body(wildcard_schema(any_attributes), tns_attributes);
  }

  bool
  accepts(const grammar& g, char ns) {
    return errors_with(g, document(child(ns))).empty();
  }

} // namespace

TEST_CASE("element wildcard: ##any accepts every namespace",
          "[validation][features][wildcard]") {
  const auto g =
      wildcard_grammar("namespace=\"##any\" processContents=\"skip\"");
  for (const char ns : {'o', 't', 'z', 'l'})
    CHECK(accepts(g, ns));
}

TEST_CASE("element wildcard: ##other accepts a namespace that is not the "
          "target namespace and is not absent",
          "[validation][features][wildcard]") {
  const auto g =
      wildcard_grammar("namespace=\"##other\" processContents=\"skip\"");
  CHECK(accepts(g, 'o'));
  CHECK(accepts(g, 'z'));
  CHECK_FALSE(accepts(g, 't'));
  CHECK_FALSE(accepts(g, 'l'));
}

TEST_CASE("element wildcard: ##local accepts the absent namespace only",
          "[validation][features][wildcard]") {
  const auto g =
      wildcard_grammar("namespace=\"##local\" processContents=\"skip\"");
  CHECK(accepts(g, 'l'));
  for (const char ns : {'o', 't', 'z'})
    CHECK_FALSE(accepts(g, ns));
}

TEST_CASE("element wildcard: ##targetNamespace accepts the target "
          "namespace only",
          "[validation][features][wildcard]") {
  const auto g = wildcard_grammar(
      "namespace=\"##targetNamespace\" processContents=\"skip\"");
  CHECK(accepts(g, 't'));
  for (const char ns : {'o', 'z', 'l'})
    CHECK_FALSE(accepts(g, ns));
}

TEST_CASE("element wildcard: a list names the namespaces",
          "[validation][features][wildcard]") {
  const auto g =
      wildcard_grammar("namespace=\"urn:o ##local\" processContents=\"skip\"");
  CHECK(accepts(g, 'o'));
  CHECK(accepts(g, 'l'));
  CHECK_FALSE(accepts(g, 't'));
  CHECK_FALSE(accepts(g, 'z'));
}

namespace {

  // The tokens of a namespace list, with the probe name that each accepts.
  const std::vector<std::pair<std::string, char>> namespace_tokens = {
      {"##targetNamespace", 't'},
      {"##local", 'l'},
      {"urn:o", 'o'},
      {"urn:z", 'z'}};

  // Builds the list that the picks select.  `listed` gets the probe names.
  std::string
  namespace_list(const std::vector<int>& picks, std::string& listed) {
    std::string list;
    for (std::size_t i = 0; i < namespace_tokens.size(); ++i) {
      if (picks[i] != 0) {
        list += namespace_tokens[i].first + ' ';
        listed += namespace_tokens[i].second;
      }
    }
    return list.empty() ? "urn:unused" : list;
  }

} // namespace

TEST_CASE("law: an enumerated element wildcard accepts exactly the "
          "namespaces of its list",
          "[validation][features][wildcard][law]") {
  CHECK(rc::check("enumerated wildcard", [] {
    const auto picks = *rc::gen::container<std::vector<int>>(
        namespace_tokens.size(), rc::gen::inRange(0, 2));
    const auto probe = *rc::gen::element('o', 't', 'z', 'l');
    std::string listed;
    const auto list = namespace_list(picks, listed);
    const auto g =
        wildcard_grammar("namespace=\"" + list + "\" processContents=\"skip\"");
    RC_LOG() << list << " probe " << probe << '\n';
    RC_ASSERT(accepts(g, probe) == (listed.find(probe) != std::string::npos));
  }));
}

TEST_CASE("element wildcard: notNamespace and notQName exclude names",
          "[validation][features][wildcard]") {
  xb::wildcard wc;
  wc.ns_constraint = xb::wildcard_ns_constraint::any;
  wc.process = xb::process_contents::skip;
  wc.except_namespaces = {"urn:z", "##local"};
  wc.except_names = {xb::qname("urn:o", "bad")};
  xb::model_group inner(xb::compositor_kind::sequence);
  inner.add_particle(xb::particle(wc, xb::occurrence{0, xb::unbounded}));
  xb::schema s;
  s.set_target_namespace("urn:t");
  s.add_complex_type(xb::complex_type(
      xb::qname("urn:t", "aType"), false, false,
      xb::content_type(xb::content_kind::element_only,
                       xb::complex_content(xb::qname(),
                                           xb::derivation_method::restriction,
                                           std::move(inner)))));
  s.add_element(
      xb::element_decl(xb::qname("urn:t", "a"), xb::qname("urn:t", "aType")));
  xb::schema_set set;
  set.add(std::move(s));
  const auto g = grammar::compile(set);
  const auto accepts_text = [&](const std::string& children) {
    return errors_with(g, document(children)).empty();
  };
  CHECK(accepts_text("<o:x/>"));
  CHECK(accepts_text("<t:x/>"));
  CHECK_FALSE(accepts_text("<z:x/>"));
  CHECK_FALSE(accepts_text("<x xmlns=\"\"/>"));
  CHECK_FALSE(accepts_text("<o:bad/>"));
}

TEST_CASE("element wildcard: processContents applies to a name in a "
          "namespace",
          "[validation][features][wildcard]") {
  const auto with = [](const std::string& process) {
    return compile_body(wildcard_schema("processContents=\"" + process + "\""),
                        tns_attributes);
  };
  const std::string known_ok = "<t:known>1</t:known>";
  const std::string known_bad = "<t:known>x</t:known>";
  const std::string unknown = "<t:unknown><t:deep/></t:unknown>";
  CHECK(errors_with(with("strict"), document(known_ok)).empty());
  CHECK(one_error(errors_with(with("strict"), document(known_bad)),
                  "Invalid value"));
  CHECK(one_error(errors_with(with("strict"), document(unknown)),
                  "not declared"));
  CHECK(errors_with(with("lax"), document(known_ok)).empty());
  CHECK(one_error(errors_with(with("lax"), document(known_bad)),
                  "Invalid value"));
  CHECK(errors_with(with("lax"), document(unknown)).empty());
  CHECK(errors_with(with("skip"), document(known_bad)).empty());
  CHECK(errors_with(with("skip"), document(unknown)).empty());
}

TEST_CASE("element wildcard: an element particle wins over a wildcard that "
          "matches the same name",
          "[validation][features][wildcard]") {
  const std::string in_sequence = R"(
    <xs:element name="s"><xs:complexType><xs:sequence>
      <xs:element name="a" type="xs:int"/>
      <xs:any processContents="skip" minOccurs="0" maxOccurs="unbounded"/>
    </xs:sequence></xs:complexType></xs:element>)";
  // The first a goes to the element particle, so its text is checked.
  CHECK(one_error(check(in_sequence, "<s><a>x</a></s>"), "Invalid value"));
  // A second a goes to the wildcard, which skips it.
  CHECK(check(in_sequence, "<s><a>1</a><a>x</a></s>").empty());
  const std::string in_choice = R"(
    <xs:element name="s"><xs:complexType><xs:choice>
      <xs:any processContents="skip"/>
      <xs:element name="a" type="xs:int"/>
    </xs:choice></xs:complexType></xs:element>)";
  CHECK(one_error(check(in_choice, "<s><a>x</a></s>"), "Invalid value"));
  CHECK(check(in_choice, "<s><b>x</b></s>").empty());
}

// -- Attribute wildcards --------------------------------------------------

namespace {

  std::string
  attribute_schema(const std::string& any_attribute) {
    return R"(<xs:element name="a"><xs:complexType>
                <xs:attribute name="p" type="xs:int"/>
                )" +
           any_attribute + R"(
              </xs:complexType></xs:element>
              <xs:attribute name="g" type="xs:int"/>)";
  }

  std::string
  with_attributes(const std::string& attributes) {
    return "<a xmlns=\"urn:t\" xmlns:t=\"urn:t\" xmlns:o=\"urn:o\" "
           "xmlns:z=\"urn:z\" " +
           attributes + "/>";
  }

  std::string
  attribute_of(char ns) {
    switch (ns) {
      case 'o':
        return "o:x=\"1\"";
      case 't':
        return "t:x=\"1\"";
      case 'z':
        return "z:x=\"1\"";
      default:
        return "x=\"1\"";
    }
  }

  grammar
  attribute_grammar(const std::string& any_attribute) {
    return compile_body(attribute_schema(any_attribute), tns_attributes);
  }

  bool
  accepts_attribute(const grammar& g, char ns) {
    return errors_with(g, with_attributes(attribute_of(ns))).empty();
  }

} // namespace

TEST_CASE("attribute wildcard: the namespace constraints select names",
          "[validation][features][attribute_wildcard]") {
  const auto with = [](const std::string& ns) {
    return attribute_grammar("<xs:anyAttribute namespace=\"" + ns +
                             "\" processContents=\"skip\"/>");
  };
  const auto other = with("##other");
  CHECK(accepts_attribute(other, 'o'));
  CHECK_FALSE(accepts_attribute(other, 't'));
  CHECK_FALSE(accepts_attribute(other, 'l'));
  const auto local = with("##local");
  CHECK(accepts_attribute(local, 'l'));
  CHECK_FALSE(accepts_attribute(local, 'o'));
  const auto target = with("##targetNamespace");
  CHECK(accepts_attribute(target, 't'));
  CHECK_FALSE(accepts_attribute(target, 'l'));
  const auto listed = with("urn:z ##local");
  CHECK(accepts_attribute(listed, 'z'));
  CHECK(accepts_attribute(listed, 'l'));
  CHECK_FALSE(accepts_attribute(listed, 'o'));
  const auto any = with("##any");
  for (const char ns : {'o', 't', 'z', 'l'})
    CHECK(accepts_attribute(any, ns));
}

TEST_CASE("law: an enumerated attribute wildcard accepts exactly the "
          "namespaces of its list",
          "[validation][features][attribute_wildcard][law]") {
  CHECK(rc::check("enumerated attribute wildcard", [] {
    const auto picks = *rc::gen::container<std::vector<int>>(
        namespace_tokens.size(), rc::gen::inRange(0, 2));
    const auto probe = *rc::gen::element('o', 't', 'z', 'l');
    std::string listed;
    const auto list = namespace_list(picks, listed);
    const auto g = attribute_grammar("<xs:anyAttribute namespace=\"" + list +
                                     "\" processContents=\"skip\"/>");
    RC_LOG() << list << " probe " << probe << '\n';
    RC_ASSERT(accepts_attribute(g, probe) ==
              (listed.find(probe) != std::string::npos));
  }));
}

TEST_CASE("attribute wildcard: notNamespace and notQName exclude names",
          "[validation][features][attribute_wildcard]") {
  xb::wildcard wc;
  wc.process = xb::process_contents::skip;
  wc.except_namespaces = {"urn:z"};
  wc.except_names = {xb::qname("urn:o", "bad")};
  xb::schema s;
  s.add_complex_type(xb::complex_type(xb::qname("", "aType"), false, false,
                                      xb::content_type(), {}, {}, wc));
  s.add_element(xb::element_decl(xb::qname("", "a"), xb::qname("", "aType")));
  xb::schema_set set;
  set.add(std::move(s));
  const auto g = grammar::compile(set);
  const auto prefix = std::string("<a xmlns:o=\"urn:o\" xmlns:z=\"urn:z\" ");
  CHECK(errors_with(g, prefix + "o:x=\"1\"/>").empty());
  CHECK(errors_with(g, prefix + "plain=\"1\"/>").empty());
  CHECK_FALSE(errors_with(g, prefix + "z:x=\"1\"/>").empty());
  CHECK_FALSE(errors_with(g, prefix + "o:bad=\"1\"/>").empty());
}

TEST_CASE("attribute wildcard: processContents checks the value with the "
          "global declaration",
          "[validation][features][attribute_wildcard]") {
  const auto with = [](const std::string& process) {
    return compile_body(attribute_schema("<xs:anyAttribute processContents=\"" +
                                         process + "\"/>"));
  };
  const auto strict = with("strict");
  CHECK(errors_with(strict, "<a g=\"1\"/>").empty());
  CHECK(one_error(errors_with(strict, "<a g=\"x\"/>"), "Invalid value"));
  CHECK(one_error(errors_with(strict, "<a h=\"1\"/>"), "not declared"));
  const auto lax = with("lax");
  CHECK(errors_with(lax, "<a h=\"1\"/>").empty());
  CHECK(one_error(errors_with(lax, "<a g=\"x\"/>"), "Invalid value"));
  const auto skip = with("skip");
  CHECK(errors_with(skip, "<a g=\"x\" h=\"1\"/>").empty());
}

TEST_CASE("attribute wildcard: a declared attribute wins over the wildcard",
          "[validation][features][attribute_wildcard]") {
  const auto g = compile_body(
      attribute_schema("<xs:anyAttribute processContents=\"skip\"/>"));
  CHECK(one_error(errors_with(g, "<a p=\"x\"/>"), "Invalid value"));
}

TEST_CASE("attribute wildcard: an attribute group brings its wildcard",
          "[validation][features][attribute_wildcard]") {
  const std::string body = R"(
    <xs:attributeGroup name="open">
      <xs:anyAttribute namespace="urn:o" processContents="skip"/>
    </xs:attributeGroup>
    <xs:attributeGroup name="outer">
      <xs:attributeGroup ref="open"/>
    </xs:attributeGroup>
    <xs:element name="a"><xs:complexType>
      <xs:attributeGroup ref="outer"/>
    </xs:complexType></xs:element>)";
  const auto g = compile_body(body);
  const std::string head = "<a xmlns:o=\"urn:o\" ";
  CHECK(errors_with(g, head + "o:x=\"1\"/>").empty());
  CHECK_FALSE(errors_with(g, head + "x=\"1\"/>").empty());
}

TEST_CASE("attribute wildcard: the wildcard of a type and the wildcards of "
          "its groups intersect",
          "[validation][features][attribute_wildcard]") {
  const std::string body = R"(
    <xs:attributeGroup name="open">
      <xs:anyAttribute namespace="urn:p urn:q" processContents="skip"/>
    </xs:attributeGroup>
    <xs:element name="a"><xs:complexType>
      <xs:attributeGroup ref="open"/>
      <xs:anyAttribute namespace="urn:o urn:p" processContents="skip"/>
    </xs:complexType></xs:element>)";
  const auto g = compile_body(body);
  const std::string head =
      "<a xmlns:o=\"urn:o\" xmlns:p=\"urn:p\" xmlns:q=\"urn:q\" ";
  CHECK(errors_with(g, head + "p:x=\"1\"/>").empty());
  CHECK_FALSE(errors_with(g, head + "o:x=\"1\"/>").empty());
  CHECK_FALSE(errors_with(g, head + "q:x=\"1\"/>").empty());
}

TEST_CASE("attribute wildcard: an extension adds to the wildcard of its "
          "base, and a restriction does not inherit it",
          "[validation][features][attribute_wildcard]") {
  const std::string body = R"(
    <xs:complexType name="B">
      <xs:anyAttribute namespace="urn:o" processContents="skip"/>
    </xs:complexType>
    <xs:complexType name="E">
      <xs:complexContent><xs:extension base="B">
        <xs:anyAttribute namespace="urn:p" processContents="skip"/>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="E2">
      <xs:complexContent><xs:extension base="B"/></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="R">
      <xs:complexContent><xs:restriction base="B"/></xs:complexContent>
    </xs:complexType>
    <xs:element name="b" type="B"/>
    <xs:element name="e" type="E"/>
    <xs:element name="e2" type="E2"/>
    <xs:element name="r" type="R"/>)";
  const auto g = compile_body(body);
  const std::string ns = " xmlns:o=\"urn:o\" xmlns:p=\"urn:p\" ";
  const auto ok = [&](const std::string& tag, const std::string& attribute) {
    return errors_with(g, "<" + tag + ns + attribute + "/>").empty();
  };
  CHECK(ok("b", "o:x=\"1\""));
  CHECK_FALSE(ok("b", "p:x=\"1\""));
  CHECK(ok("e", "o:x=\"1\""));
  CHECK(ok("e", "p:x=\"1\""));
  CHECK(ok("e2", "o:x=\"1\""));
  CHECK_FALSE(ok("e2", "p:x=\"1\""));
  CHECK_FALSE(ok("r", "o:x=\"1\""));
}

// -- Open content ---------------------------------------------------------

namespace {

  std::string
  open_content_schema(const std::string& mode, std::size_t children) {
    std::string sequence;
    for (std::size_t i = 0; i < children; ++i) {
      sequence +=
          "<xs:element name=\"c" + std::to_string(i) + "\" type=\"xs:int\"/>";
    }
    return "<xs:element name=\"a\"><xs:complexType><xs:openContent mode=\"" +
           mode +
           "\"><xs:any namespace=\"##other\" processContents=\"skip\"/>"
           "</xs:openContent><xs:sequence>" +
           sequence + "</xs:sequence></xs:complexType></xs:element>";
  }

  // The document of children c0..c(n-1) with a foreign element before
  // each child i in `slots` (the slot n is the end).
  std::string
  open_document(std::size_t children, const std::vector<std::size_t>& slots) {
    std::string xml = "<a xmlns:o=\"urn:o\">";
    for (std::size_t position = 0; position <= children; ++position) {
      for (const auto slot : slots) {
        if (slot == position) xml += "<o:x/>";
      }
      if (position < children) {
        xml += "<c" + std::to_string(position) + ">1</c" +
               std::to_string(position) + ">";
      }
    }
    return xml + "</a>";
  }

} // namespace

TEST_CASE("open content: interleave accepts foreign elements everywhere",
          "[validation][features][open_content]") {
  const auto body = open_content_schema("interleave", 2);
  CHECK(check(body, "<a xmlns:o=\"urn:o\"><o:x/><c0>1</c0><o:x/><c1>2</c1>"
                    "<o:x/></a>")
            .empty());
  CHECK(check(body, "<a><c0>1</c0><c1>2</c1></a>").empty());
  CHECK_FALSE(check(body, "<a xmlns:o=\"urn:o\"><c1>2</c1></a>").empty());
  CHECK_FALSE(check(body, "<a><c0>1</c0><u/><c1>2</c1></a>").empty());
}

TEST_CASE("open content: suffix accepts foreign elements at the end only",
          "[validation][features][open_content]") {
  const auto body = open_content_schema("suffix", 2);
  CHECK(check(body, "<a xmlns:o=\"urn:o\"><c0>1</c0><c1>2</c1><o:x/><o:x/></a>")
            .empty());
  CHECK_FALSE(check(body, "<a xmlns:o=\"urn:o\"><c0>1</c0><o:x/><c1>2</c1></a>")
                  .empty());
  CHECK_FALSE(check(body, "<a xmlns:o=\"urn:o\"><o:x/><c0>1</c0><c1>2</c1></a>")
                  .empty());
}

TEST_CASE("open content: the wildcard of the open content applies",
          "[validation][features][open_content]") {
  const std::string body = R"(
    <xs:element name="known" type="xs:int"/>
    <xs:element name="a"><xs:complexType>
      <xs:openContent mode="suffix">
        <xs:any processContents="strict"/>
      </xs:openContent>
      <xs:sequence><xs:element name="c" type="xs:int"/></xs:sequence>
    </xs:complexType></xs:element>)";
  CHECK(check(body, "<a><c>1</c><known>2</known></a>").empty());
  CHECK(one_error(check(body, "<a><c>1</c><known>x</known></a>"),
                  "Invalid value"));
  CHECK(one_error(check(body, "<a><c>1</c><unknown/></a>"), "not declared"));
}

TEST_CASE("law: interleave open content accepts a foreign element at each "
          "slot, suffix open content only at the end",
          "[validation][features][open_content][law]") {
  CHECK(rc::check("open content by slot", [] {
    const auto children = *rc::gen::inRange<std::size_t>(1, 5);
    const auto slots = *rc::gen::container<std::vector<std::size_t>>(
        rc::gen::inRange<std::size_t>(0, children + 1));
    const auto xml = open_document(children, slots);
    RC_LOG() << xml << '\n';
    const bool all_at_end =
        std::all_of(slots.begin(), slots.end(),
                    [&](std::size_t slot) { return slot == children; });
    RC_ASSERT(check(open_content_schema("interleave", children), xml).empty());
    RC_ASSERT(check(open_content_schema("suffix", children), xml).empty() ==
              all_at_end);
  }));
}

TEST_CASE("open content: the default open content applies to a type "
          "without its own, and mode none opts out",
          "[validation][features][open_content]") {
  const std::string body = R"(
    <xs:defaultOpenContent mode="suffix">
      <xs:any namespace="##other" processContents="skip"/>
    </xs:defaultOpenContent>
    <xs:element name="a"><xs:complexType><xs:sequence>
      <xs:element name="c" type="xs:int"/>
    </xs:sequence></xs:complexType></xs:element>
    <xs:element name="n"><xs:complexType>
      <xs:openContent mode="none"/>
      <xs:sequence><xs:element name="c" type="xs:int"/></xs:sequence>
    </xs:complexType></xs:element>
    <xs:element name="e"><xs:complexType/></xs:element>)";
  const std::string ns = " xmlns:o=\"urn:o\"";
  CHECK(check(body, "<a" + ns + "><c>1</c><o:x/></a>").empty());
  CHECK_FALSE(check(body, "<a" + ns + "><o:x/><c>1</c></a>").empty());
  CHECK_FALSE(check(body, "<n" + ns + "><c>1</c><o:x/></n>").empty());
  CHECK_FALSE(check(body, "<e" + ns + "><o:x/></e>").empty());
}

TEST_CASE("open content: appliesToEmpty extends the default to empty types",
          "[validation][features][open_content]") {
  const std::string body = R"(
    <xs:defaultOpenContent mode="interleave" appliesToEmpty="true">
      <xs:any namespace="##other" processContents="skip"/>
    </xs:defaultOpenContent>
    <xs:element name="e"><xs:complexType/></xs:element>)";
  CHECK(check(body, "<e xmlns:o=\"urn:o\"><o:x/></e>").empty());
  CHECK_FALSE(check(body, "<e><u/></e>").empty());
}

// -- Conditional type assignment ------------------------------------------

namespace {

  const std::string cta_types = R"(
    <xs:complexType name="A">
      <xs:sequence><xs:element name="x" type="xs:int"/></xs:sequence>
      <xs:attribute name="kind" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="A2">
      <xs:complexContent><xs:extension base="A">
        <xs:sequence><xs:element name="x2" type="xs:int"/></xs:sequence>
      </xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="B">
      <xs:sequence><xs:element name="y" type="xs:string"/></xs:sequence>
      <xs:attribute name="kind" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="D">
      <xs:sequence><xs:element name="z" type="xs:string"/></xs:sequence>
      <xs:attribute name="kind" type="xs:string"/>
    </xs:complexType>)";

  const std::string cta_element = R"(
    <xs:element name="e" type="D">
      <xs:alternative test="@kind = 'a'" type="A"/>
      <xs:alternative test='@kind="b"' type="B"/>
    </xs:element>)";

  std::vector<validation_error>
  cta(const std::string& element, const std::string& xml) {
    return check(cta_types + element, xml);
  }

} // namespace

TEST_CASE("type alternatives: the first true test selects the type",
          "[validation][features][cta]") {
  CHECK(cta(cta_element, "<e kind=\"a\"><x>1</x></e>").empty());
  CHECK(cta(cta_element, "<e kind=\"b\"><y>t</y></e>").empty());
  CHECK(first_error(cta(cta_element, "<e kind=\"a\"><y>t</y></e>"),
                    "Unexpected element y"));
  CHECK(first_error(cta(cta_element, "<e kind=\"b\"><x>1</x></e>"),
                    "Unexpected element x"));
}

TEST_CASE("type alternatives: the declared type applies when no test is true",
          "[validation][features][cta]") {
  CHECK(cta(cta_element, "<e kind=\"c\"><z>t</z></e>").empty());
  CHECK(cta(cta_element, "<e><z>t</z></e>").empty());
  CHECK_FALSE(cta(cta_element, "<e><x>1</x></e>").empty());
}

TEST_CASE("type alternatives: a default alternative replaces the declared "
          "type",
          "[validation][features][cta]") {
  const std::string element = R"(
    <xs:element name="e" type="D">
      <xs:alternative test="@kind = 'a'" type="A"/>
      <xs:alternative type="B"/>
    </xs:element>)";
  CHECK(cta(element, "<e><y>t</y></e>").empty());
  CHECK(cta(element, "<e kind=\"a\"><x>1</x></e>").empty());
  CHECK_FALSE(cta(element, "<e><z>t</z></e>").empty());
}

TEST_CASE("type alternatives: != is false when the attribute is absent",
          "[validation][features][cta]") {
  const std::string element = R"(
    <xs:element name="e" type="D">
      <xs:alternative test="@kind != 'a'" type="B"/>
    </xs:element>)";
  CHECK(cta(element, "<e kind=\"q\"><y>t</y></e>").empty());
  CHECK(cta(element, "<e kind=\"a\"><z>t</z></e>").empty());
  // XPath compares an absent attribute as the empty sequence: false.
  CHECK(cta(element, "<e><z>t</z></e>").empty());
}

TEST_CASE("type alternatives: a local element can have alternatives",
          "[validation][features][cta]") {
  const std::string element = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="e" type="D" maxOccurs="unbounded">
        <xs:alternative test="@kind = 'a'" type="A"/>
      </xs:element>
    </xs:sequence></xs:complexType></xs:element>)";
  CHECK(
      cta(element, "<r><e kind=\"a\"><x>1</x></e><e><z>t</z></e></r>").empty());
  CHECK_FALSE(cta(element, "<r><e><x>1</x></e></r>").empty());
}

TEST_CASE("type alternatives: xsi:type must derive from the selected type",
          "[validation][features][cta][xsi_type]") {
  const std::string head = "<e" + xsi_decl + " kind=\"a\" ";
  CHECK(cta(cta_element, head + "xsi:type=\"A2\"><x>1</x><x2>2</x2></e>")
            .empty());
  CHECK(one_error(cta(cta_element, head + "xsi:type=\"B\"><y>t</y></e>"),
                  "not derived"));
}

TEST_CASE("type alternatives: a test outside the subset is a compile error "
          "with a clear message",
          "[validation][features][cta]") {
  for (const std::string test : {"@k:a = 'x'", "@kind = 'a",
                                 "@kind = 'a' + 'b'", "matches(@kind,'a')"}) {
    const std::string element =
        "<xs:element name=\"e\" type=\"D\"><xs:alternative test=\"" +
        in_attribute(test) + "\" type=\"A\"/></xs:element>";
    const auto message = compile_message(cta_types + element);
    INFO(test << " -> " << message);
    CHECK(contains(message, "not supported"));
    CHECK(contains(message, test));
  }
}

TEST_CASE("type alternatives: a type that is not defined is a compile error",
          "[validation][features][cta]") {
  const std::string element = R"(
    <xs:element name="e" type="D">
      <xs:alternative test="@kind = 'a'" type="Missing"/>
    </xs:element>)";
  CHECK(contains(compile_message(cta_types + element), "Missing"));
}

namespace {

  // One alternative of the law below: the test is "@k <op> '<value>'" and
  // the type is the type with the number `index`.
  struct alternative_form {
    bool not_equal = false;
    char value = 'a'; ///< 'a' or 'b'.
  };

  // The reference of the selection: the first alternative whose test is
  // true gives its type.  When no test is true, the declared type applies.
  // A test is false when the attribute is absent.  The result is the index
  // of the type, or alternatives.size() for the declared type.
  std::size_t
  reference_selection(const std::vector<alternative_form>& alternatives,
                      std::optional<char> attribute) {
    const auto is_true = [&attribute](const alternative_form& a) {
      return attribute.has_value() && ((a.value == *attribute) != a.not_equal);
    };
    return std::size_t(
        std::find_if(alternatives.begin(), alternatives.end(), is_true) -
        alternatives.begin());
  }

  // The types T0..T3 hold one element each (c0..c3); the declared type D
  // holds z.  The names of the elements tell the types apart.
  const std::string selection_types = R"(
    <xs:complexType name="T0">
      <xs:sequence><xs:element name="c0" type="xs:string"/></xs:sequence>
      <xs:attribute name="k" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="T1">
      <xs:sequence><xs:element name="c1" type="xs:string"/></xs:sequence>
      <xs:attribute name="k" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="T2">
      <xs:sequence><xs:element name="c2" type="xs:string"/></xs:sequence>
      <xs:attribute name="k" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="T3">
      <xs:sequence><xs:element name="c3" type="xs:string"/></xs:sequence>
      <xs:attribute name="k" type="xs:string"/>
    </xs:complexType>
    <xs:complexType name="D">
      <xs:sequence><xs:element name="z" type="xs:string"/></xs:sequence>
      <xs:attribute name="k" type="xs:string"/>
    </xs:complexType>)";

  std::string
  selection_element(const std::vector<alternative_form>& alternatives) {
    std::string xml = "<xs:element name=\"e\" type=\"D\">";
    for (std::size_t i = 0; i < alternatives.size(); ++i) {
      xml += std::string("<xs:alternative test=\"@k ") +
             (alternatives[i].not_equal ? "!=" : "=") + " '" +
             alternatives[i].value + "'\" type=\"T" + std::to_string(i) +
             "\"/>";
    }
    return xml + "</xs:element>";
  }

  std::string
  child_of_selection(std::size_t selected, std::size_t alternative_count) {
    return selected < alternative_count ? "c" + std::to_string(selected) : "z";
  }

  rc::Gen<alternative_form>
  gen_alternative_form() {
    return rc::gen::apply(
        [](bool not_equal, char value) {
          return alternative_form{not_equal, value};
        },
        rc::gen::arbitrary<bool>(), rc::gen::element('a', 'b'));
  }

} // namespace

TEST_CASE("law: the type of the first true alternative holds the content",
          "[validation][features][cta][law]") {
  CHECK(rc::check("alternative selection", [] {
    const auto count = *rc::gen::inRange<std::size_t>(1, 5);
    const auto alternatives =
        *rc::gen::container<std::vector<alternative_form>>(
            count, gen_alternative_form());
    // The value of the attribute: absent, a, b or c.
    const auto attribute =
        *rc::gen::element<std::optional<char>>(std::nullopt, 'a', 'b', 'c');
    const auto selected = reference_selection(alternatives, attribute);
    // Half of the documents use the child of the selected type.
    const auto child = *rc::gen::oneOf(
        rc::gen::just(child_of_selection(selected, alternatives.size())),
        rc::gen::element<std::string>("c0", "c1", "c2", "c3", "z"));
    const std::string head =
        attribute ? std::string(" k=\"") + *attribute + "\"" : "";
    const auto xml = "<e" + head + "><" + child + ">t</" + child + "></e>";
    const auto errors =
        check(selection_types + selection_element(alternatives), xml);
    RC_LOG() << selection_element(alternatives) << '\n'
             << xml << '\n'
             << dump(errors);
    RC_CLASSIFY(!attribute, "attribute absent");
    RC_CLASSIFY(selected == alternatives.size(), "declared type");
    RC_CLASSIFY(selected == 0, "first alternative");
    RC_CLASSIFY(selected > 0 && selected < alternatives.size(),
                "later alternative");
    RC_CLASSIFY(alternatives.size() == 4, "four alternatives");
    RC_ASSERT(errors.empty() ==
              (child == child_of_selection(selected, alternatives.size())));
  }));
}

// -- parse_cta_test -------------------------------------------------------

TEST_CASE("parse_cta_test: reads the two forms",
          "[validation][features][cta][parse]") {
  const auto equal = xb::parse_cta_test("@kind = 'a'");
  REQUIRE(equal);
  CHECK(equal->attribute() == xb::qname("", "kind"));
  CHECK(equal->op() == xb::cta_operator::equal);
  CHECK(equal->value() == "a");
  const auto different = xb::parse_cta_test("  @kind!=\"b c\"  ");
  REQUIRE(different);
  CHECK(different->attribute() == xb::qname("", "kind"));
  CHECK(different->op() == xb::cta_operator::not_equal);
  CHECK(different->value() == "b c");
}

// The fields of a test are set by parse_cta_test only.  A caller cannot make
// a test with an operator text that the generated code would paste.
static_assert(!std::is_constructible_v<xb::cta_condition, xb::qname,
                                       xb::cta_operator, std::string>);
static_assert(!std::is_default_constructible_v<xb::cta_condition>);

TEST_CASE("cta_condition: the C++ text of an operator is made in one place",
          "[validation][features][cta][parse]") {
  const auto equal = xb::parse_cta_test("@k = 'a'");
  const auto different = xb::parse_cta_test("@k != 'a'");
  REQUIRE(equal);
  REQUIRE(different);
  const auto equal_code = equal->cpp_condition("reader");
  const auto different_code = different->cpp_condition("reader");
  CHECK(contains(equal_code, ".attribute_value(i) == \"a\""));
  CHECK(contains(different_code, ".attribute_value(i) != \"a\""));
}

TEST_CASE("require_cta_test: a test outside the subset has one message",
          "[validation][features][cta][parse]") {
  CHECK(xb::require_cta_test("@k = 'a'", xb::qname("urn:t", "e")).value() ==
        "a");
  try {
    (void)xb::require_cta_test("@a and @b", xb::qname("urn:t", "e"));
    FAIL("no exception");
  } catch (const std::invalid_argument& error) {
    CHECK(std::string(error.what()) ==
          "The type alternative test '@a and @b' of the element {urn:t}e is "
          "not supported.  Use @name = 'value' or @name != 'value'.");
  }
}

TEST_CASE("parse_cta_test: a value may hold = and !",
          "[validation][features][cta][parse]") {
  const auto value = xb::parse_cta_test("@k = 'a!=b'");
  REQUIRE(value);
  CHECK(value->attribute() == xb::qname("", "k"));
  CHECK(value->op() == xb::cta_operator::equal);
  CHECK(value->value() == "a!=b");
  const auto quote = xb::parse_cta_test("@k = \"it's\"");
  REQUIRE(quote);
  CHECK(quote->value() == "it's");
}

TEST_CASE("parse_cta_test: everything else is outside the subset",
          "[validation][features][cta][parse]") {
  for (const std::string test : {"",
                                 "@",
                                 "@k",
                                 "k = 'a'",
                                 "@k = a",
                                 "@k = 'a",
                                 "@k = 'a\"",
                                 "@ = 'a'",
                                 "@k < 'a'",
                                 "@k <= 'a'",
                                 "@k >= 'a'",
                                 "@k == 'a'",
                                 "@k eq 'a'",
                                 "@p:k = 'a'",
                                 "@k = 'a' and @j = 'b'",
                                 "@k = 'a' or @j = 'b'",
                                 "@k = 'a' 'b'",
                                 "@k = ''' ",
                                 "@1k = 'a'",
                                 "@k j = 'a'",
                                 "@k = 'a' + 'b'",
                                 "@*  = 'a'",
                                 "count(@k) = 1"}) {
    INFO(test);
    CHECK_FALSE(xb::parse_cta_test(test));
  }
}

TEST_CASE("parse_cta_test: the name of the attribute is an XML NCName",
          "[validation][features][cta][parse]") {
  CHECK(xb::parse_cta_test("@gr\xC3\xB6\xC3\x9F"
                           "e = 'x'"));
  CHECK(xb::parse_cta_test("@_k.1-b = 'x'"));
  CHECK_FALSE(xb::parse_cta_test("@a:b = 'x'"));
  CHECK_FALSE(xb::parse_cta_test("@-k = 'x'"));
  CHECK_FALSE(xb::parse_cta_test("@1k = 'x'"));
}

TEST_CASE("parse_cta_test: each XML white space character may stand around a "
          "token",
          "[validation][features][cta][parse]") {
  CHECK(xb::parse_cta_test("\t@k\n=\r'v'\t"));
  CHECK(xb::parse_cta_test("\n@k\t!=\n'v'\r\n"));
}

TEST_CASE("type alternatives: a non-ASCII attribute name selects the type",
          "[validation][features][cta]") {
  const std::string body =
      "<xs:complexType name=\"Base\"><xs:attribute name=\"gr\xC3\xB6\xC3\x9F"
      "e\" type=\"xs:string\"/></xs:complexType>"
      "<xs:complexType name=\"Other\"><xs:sequence>"
      "<xs:element name=\"x\" type=\"xs:string\"/></xs:sequence>"
      "<xs:attribute name=\"gr\xC3\xB6\xC3\x9F"
      "e\" type=\"xs:string\"/></xs:complexType>"
      "<xs:element name=\"e\" type=\"Base\">"
      "<xs:alternative test=\"@gr\xC3\xB6\xC3\x9F"
      "e = 'x'\" type=\"Other\"/></xs:element>";
  CHECK(check(body, "<e gr\xC3\xB6\xC3\x9F"
                    "e=\"x\"><x>t</x></e>")
            .empty());
  CHECK(check(body, "<e gr\xC3\xB6\xC3\x9F"
                    "e=\"y\"/>")
            .empty());
  CHECK_FALSE(check(body, "<e gr\xC3\xB6\xC3\x9F"
                          "e=\"y\"><x>t</x></e>")
                  .empty());
}

TEST_CASE("xsi:type: a prefix or a local name that is not an NCName is not a "
          "QName",
          "[validation][features][xsi_type]") {
  const std::string body = R"(<xs:element name="e" type="xs:anyType"/>)";
  for (const std::string value :
       {"1a", "a:1b", "1a:b", "a b", "a:b:c", ":a", "a:", "-a"}) {
    INFO(value);
    const auto errors =
        check(body, "<e" + xsi_decl + " xsi:type=\"" + value + "\"/>");
    REQUIRE(errors.size() == 1);
    CHECK(contains(errors[0].message, "is not a QName"));
  }
}

TEST_CASE("law: parse_cta_test reads what the form writes",
          "[validation][features][cta][parse][law]") {
  CHECK(rc::check("round trip", [] {
    // A name that starts with '_' is rare in a plain generator: bias it.
    const auto head = *rc::gen::oneOf(
        rc::gen::just('_'), rc::gen::elementOf(std::string("abcxyzABCXYZ_")));
    const auto tail = *rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("abcxyzABCXYZ_019.-")));
    const std::string name = std::string(1, head) + tail;
    const auto quote = *rc::gen::element('\'', '"');
    // The value can hold the other kind of quote, but not its own.
    const char other_quote = quote == '"' ? '\'' : '"';
    const auto body = *rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("ab =!<>c d/@-") + other_quote));
    RC_CLASSIFY(body.find(other_quote) != std::string::npos,
                "value holds the other quote");
    const auto not_equal = *rc::gen::arbitrary<bool>();
    bool padded = false;
    const auto pad = [&padded] {
      const auto width = *rc::gen::inRange<std::size_t>(0, 3);
      padded = padded || width > 0;
      return std::string(width, ' ');
    };
    const std::string text = pad() + "@" + name + pad() +
                             (not_equal ? "!=" : "=") + pad() + quote + body +
                             quote + pad();
    RC_CLASSIFY(not_equal, "operator !=");
    RC_CLASSIFY(!not_equal, "operator =");
    RC_CLASSIFY(padded, "white space padding");
    RC_CLASSIFY(!padded, "no padding");
    RC_CLASSIFY(head == '_', "the name starts with an underscore");
    RC_LOG() << '[' << text << "]\n";
    const auto parsed = xb::parse_cta_test(text);
    RC_ASSERT(parsed.has_value());
    RC_ASSERT(parsed->attribute() == xb::qname("", name));
    RC_ASSERT(parsed->op() == (not_equal ? xb::cta_operator::not_equal
                                         : xb::cta_operator::equal));
    RC_ASSERT(parsed->value() == body);
  }));
}

// -- The meaning of a test: one definition for the validator and the code
// generator -------------------------------------------------------------

TEST_CASE("cta_condition::holds: an absent attribute makes both forms false",
          "[validation][features][cta][holds]") {
  const auto equals = xb::parse_cta_test("@a = 'v'");
  const auto differs = xb::parse_cta_test("@a != 'v'");
  const auto equals_empty = xb::parse_cta_test("@a = ''");
  const auto differs_empty = xb::parse_cta_test("@a != ''");
  REQUIRE(equals);
  REQUIRE(differs);
  REQUIRE(equals_empty);
  REQUIRE(differs_empty);
  CHECK_FALSE(equals->holds(std::nullopt));
  CHECK_FALSE(differs->holds(std::nullopt));
  CHECK_FALSE(equals_empty->holds(std::nullopt));
  CHECK_FALSE(differs_empty->holds(std::nullopt));
  CHECK(equals->holds("v"));
  CHECK_FALSE(equals->holds("w"));
  CHECK(differs->holds("w"));
  CHECK(differs->holds(""));
  CHECK_FALSE(differs->holds("v"));
  CHECK(equals_empty->holds(""));
  CHECK_FALSE(differs_empty->holds(""));
}

TEST_CASE("law: cta_condition::holds is the XPath comparison of a present "
          "attribute",
          "[validation][features][cta][holds][law]") {
  CHECK(rc::check("holds equals the model", [] {
    const auto value = *rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("abc ")));
    // The attribute value equals `value` about a third of the time.
    const bool same = *rc::gen::inRange(0, 3) == 0;
    const auto other = same ? value
                            : *rc::gen::container<std::string>(
                                  rc::gen::elementOf(std::string("abc ")));
    const auto not_equal = *rc::gen::arbitrary<bool>();
    const auto present = *rc::gen::arbitrary<bool>();
    RC_CLASSIFY(present && other == value, "present and equal");
    RC_CLASSIFY(present && other != value, "present and not equal");
    RC_CLASSIFY(!present, "absent");
    RC_CLASSIFY(not_equal, "operator !=");
    RC_CLASSIFY(!not_equal, "operator =");
    const auto condition = xb::parse_cta_test(
        std::string("@a ") + (not_equal ? "!=" : "=") + " '" + value + "'");
    RC_ASSERT(condition.has_value());
    const auto got = condition->holds(
        present ? std::optional<std::string_view>(other) : std::nullopt);
    RC_ASSERT(got == (present && ((other == value) != not_equal)));
  }));
}

TEST_CASE("law: the validator selects the type as cta_condition::holds says",
          "[validation][features][cta][holds][law]") {
  // One grammar for each operator.
  const auto grammar_for = [](const std::string& test) {
    return compile_body(cta_types + R"(
    <xs:element name="e" type="D">
      <xs:alternative test=")" +
                        test + R"(" type="B"/>
    </xs:element>)");
  };
  const std::string not_equal_test = "@kind != 'a'";
  const std::string equal_test = "@kind = 'a'";
  const auto not_equal_grammar = grammar_for(not_equal_test);
  const auto equal_grammar = grammar_for(equal_test);
  CHECK(rc::check("type alternative", [&] {
    const auto kind = *rc::gen::elementOf(
        std::vector<std::optional<std::string>>{std::nullopt, "", "a", "b"});
    const bool not_equal = *rc::gen::arbitrary<bool>();
    const auto& g = not_equal ? not_equal_grammar : equal_grammar;
    RC_CLASSIFY(not_equal, "operator !=");
    RC_CLASSIFY(!not_equal, "operator =");
    RC_CLASSIFY(!kind, "attribute absent");
    RC_CLASSIFY(kind && *kind == "a", "attribute equal to the value");
    RC_CLASSIFY(kind && *kind != "a", "attribute not equal to the value");
    const bool holds =
        xb::parse_cta_test(not_equal ? not_equal_test : equal_test)
            ->holds(kind ? std::optional<std::string_view>(*kind)
                         : std::nullopt);
    // B holds y, and D holds z.
    const std::string attribute = kind ? " kind=\"" + *kind + "\"" : "";
    const std::string child = holds ? "<y>t</y>" : "<z>t</z>";
    RC_ASSERT(errors_with(g, "<e" + attribute + ">" + child + "</e>").empty());
  }));
}

// -- Conformance of the instance rules ----------------------------------------

TEST_CASE("xsi:nil: xsi:nil=\"false\" on an element that is not nillable is an "
          "error",
          "[validation][features][nil]") {
  const std::string body = R"(<xs:element name="b" type="xs:int"/>)";
  const auto with = [&](const std::string& value) {
    return check(body, "<b" + xsi_decl + " xsi:nil=\"" + value + "\">5</b>");
  };
  CHECK(one_error(with("false"), "not nillable"));
  CHECK(one_error(with("0"), "not nillable"));
  CHECK(one_error(with("true"), "not nillable"));
  CHECK(check(body, "<b>5</b>").empty());
}

TEST_CASE("element wildcard: an element declaration wins over a wildcard "
          "before it, also for the rest of the model",
          "[validation][features][wildcard]") {
  const std::string body = R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:any minOccurs="0" processContents="skip"/>
      <xs:element name="a"/>
    </xs:sequence></xs:complexType></xs:element>)";
  CHECK(check(body, "<r><a/></r>").empty());
  CHECK(check(body, "<r><x/><a/></r>").empty());
  // The first a is the declaration.  There is no place for the second one.
  CHECK(first_error(check(body, "<r><a/><a/></r>"), "Unexpected element a"));
  CHECK(
      first_error(check(body, "<r><x/><a/><a/></r>"), "Unexpected element a"));
}

namespace {

  std::string
  open_content_choice_schema(const std::string& mode) {
    return R"(
      <xs:element name="r"><xs:complexType>
        <xs:openContent mode=")" +
           mode + R"("><xs:any processContents="skip"/></xs:openContent>
        <xs:sequence>
          <xs:element name="a"/>
          <xs:sequence minOccurs="0">
            <xs:element name="b"/>
            <xs:element name="c"/>
          </xs:sequence>
        </xs:sequence>
      </xs:complexType></xs:element>)";
  }

} // namespace

TEST_CASE("open content: an element goes to the open content only when the "
          "content model has no place for it",
          "[validation][features][open_content]") {
  for (const std::string mode : {"suffix", "interleave"}) {
    INFO(mode);
    const auto body = open_content_choice_schema(mode);
    CHECK(check(body, "<r><a/></r>").empty());
    CHECK(check(body, "<r><a/><b/><c/></r>").empty());
    CHECK(check(body, "<r><a/><x/></r>").empty());
    CHECK(check(body, "<r><a/><x/><y/></r>").empty());
    CHECK(check(body, "<r><a/><b/><c/><x/></r>").empty());
    // b is in the content model, so it starts the optional sequence, and c
    // must follow.  The open content does not take b.
    CHECK(first_error(check(body, "<r><a/><b/></r>"), "incomplete"));
  }
}

TEST_CASE("open content: a wildcard of the content model wins over the "
          "wildcard of the open content",
          "[validation][features][open_content]") {
  for (const std::string mode : {"suffix", "interleave"}) {
    INFO(mode);
    const std::string body = R"(
      <xs:element name="r"><xs:complexType>
        <xs:openContent mode=")" +
                             mode + R"("><xs:any processContents="strict"/>
        </xs:openContent>
        <xs:sequence>
          <xs:any processContents="skip" minOccurs="0"/>
        </xs:sequence>
      </xs:complexType></xs:element>)";
    // The first x is the wildcard of the content model: it is skipped.  The
    // second x goes to the open content, which is strict.
    CHECK(check(body, "<r><x/></r>").empty());
    CHECK(first_error(check(body, "<r><x/><x/></r>"), "not declared"));
  }
}

TEST_CASE("extension: an xs:all that extends an xs:all is one all group",
          "[validation][features][all]") {
  const std::string body = R"(
    <xs:complexType name="B"><xs:all>
      <xs:element name="a"/><xs:element name="b"/>
    </xs:all></xs:complexType>
    <xs:complexType name="D"><xs:complexContent>
      <xs:extension base="B"><xs:all><xs:element name="c"/></xs:all></xs:extension>
    </xs:complexContent></xs:complexType>
    <xs:element name="r" type="D"/>)";
  CHECK(check(body, "<r><a/><b/><c/></r>").empty());
  CHECK(check(body, "<r><c/><a/><b/></r>").empty());
  CHECK(check(body, "<r><b/><c/><a/></r>").empty());
  CHECK_FALSE(check(body, "<r><a/><b/></r>").empty());
  CHECK_FALSE(check(body, "<r><a/><b/><c/><c/></r>").empty());
}

TEST_CASE("extension: an xs:all group that a named group holds is one all "
          "group with the group of the extension",
          "[validation][features][all]") {
  const std::string in_base = R"(
    <xs:group name="g"><xs:all><xs:element name="a"/></xs:all></xs:group>
    <xs:complexType name="B"><xs:group ref="g"/></xs:complexType>
    <xs:complexType name="D"><xs:complexContent>
      <xs:extension base="B"><xs:all><xs:element name="c"/></xs:all></xs:extension>
    </xs:complexContent></xs:complexType>
    <xs:element name="e" type="D"/>)";
  CHECK(check(in_base, "<e><a/><c/></e>").empty());
  CHECK(check(in_base, "<e><c/><a/></e>").empty());
  CHECK_FALSE(check(in_base, "<e><a/></e>").empty());

  const std::string in_extension = R"(
    <xs:group name="gc"><xs:all><xs:element name="c"/></xs:all></xs:group>
    <xs:complexType name="B"><xs:all><xs:element name="a"/></xs:all></xs:complexType>
    <xs:complexType name="D"><xs:complexContent>
      <xs:extension base="B"><xs:group ref="gc"/></xs:extension>
    </xs:complexContent></xs:complexType>
    <xs:element name="e" type="D"/>)";
  CHECK(check(in_extension, "<e><a/><c/></e>").empty());
  CHECK(check(in_extension, "<e><c/><a/></e>").empty());
  CHECK_FALSE(check(in_extension, "<e><c/></e>").empty());
}

TEST_CASE("extension: a sequence that extends an xs:all stays a sequence "
          "after the group",
          "[validation][features][all]") {
  const std::string body = R"(
    <xs:complexType name="B"><xs:all>
      <xs:element name="a"/><xs:element name="b"/>
    </xs:all></xs:complexType>
    <xs:complexType name="D"><xs:complexContent>
      <xs:extension base="B"><xs:sequence><xs:element name="c"/></xs:sequence></xs:extension>
    </xs:complexContent></xs:complexType>
    <xs:element name="r" type="D"/>)";
  CHECK(check(body, "<r><b/><a/><c/></r>").empty());
  CHECK_FALSE(check(body, "<r><c/><a/><b/></r>").empty());
}

TEST_CASE("fixed value: an element with mixed content keeps its fixed text",
          "[validation][features][fixed]") {
  const std::string body = R"(
    <xs:element name="m" fixed="hi"><xs:complexType mixed="true">
      <xs:sequence><xs:element name="x" minOccurs="0"/></xs:sequence>
    </xs:complexType></xs:element>)";
  CHECK(check(body, "<m/>").empty());
  CHECK(check(body, "<m>hi</m>").empty());
  CHECK(one_error(check(body, "<m>ho</m>"), "fixed value"));
  CHECK(one_error(check(body, "<m> hi</m>"), "fixed value"));
  CHECK(one_error(check(body, "<m>hi<x/></m>"), "fixed value"));
  CHECK(one_error(check(body, "<m><x/></m>"), "fixed value"));
}

TEST_CASE(
    "XSD default attributes apply after explicit uses and survive inheritance",
    "[validation][features]") {
  const auto g = compile_body(R"(
    <xs:attributeGroup name="defaults"><xs:attribute name="a" type="xs:int" use="required"/></xs:attributeGroup>
    <xs:complexType name="Base"/>
    <xs:complexType name="Derived" defaultAttributesApply="false">
      <xs:complexContent><xs:extension base="Base"/></xs:complexContent>
    </xs:complexType>
    <xs:element name="r" type="Derived"/>
    <xs:element name="off"><xs:complexType defaultAttributesApply="false"/></xs:element>
    <xs:element name="own"><xs:complexType><xs:attribute name="a" type="xs:string"/></xs:complexType></xs:element>)",
                              "defaultAttributes='defaults'");
  CHECK(errors_with(g, "<r a='2'/>").empty());
  CHECK_FALSE(errors_with(g, "<r/>").empty());
  CHECK_FALSE(errors_with(g, "<r a='x'/>").empty());
  CHECK(errors_with(g, "<off/>").empty());
  CHECK_FALSE(errors_with(g, "<off a='2'/>").empty());
  CHECK(errors_with(g, "<own a='x'/>").empty());
}

TEST_CASE("XSD derivation controls use schema defaults and local overrides",
          "[validation][features]") {
  const std::string base = R"(<xs:complexType name="B" block=""/>
    <xs:complexType name="E"><xs:complexContent><xs:extension base="B"/></xs:complexContent></xs:complexType>
    <xs:element name="r" type="B" )";
  const auto xml = "<r" + xsi_decl + " xsi:type='E'/>";
  for (const std::string setting : {"block='extension'", "block='#all'", ""}) {
    const auto g =
        compile_body(base + setting + "/>", "blockDefault='extension'");
    CHECK_FALSE(errors_with(g, xml).empty());
    CHECK(errors_with(g, "<r/>").empty());
  }
  CHECK(
      errors_with(compile_body(base + "block=''/>", "blockDefault='#all'"), xml)
          .empty());
  CHECK_THROWS_AS(compile_body(base + "/>", "finalDefault='extension'"),
                  std::invalid_argument);
  CHECK_THROWS_AS(
      compile_body(
          "<xs:simpleType name='B' final='restriction'><xs:restriction "
          "base='xs:int'/></xs:simpleType><xs:simpleType "
          "name='D'><xs:restriction base='B'/></xs:simpleType>"),
      std::invalid_argument);
}

TEST_CASE("XSD substitution blocking and multiple heads across schemas",
          "[validation][features]") {
  const auto base = schema_text(R"(
    <xs:element name="h" type="xs:int" block="substitution"/>
    <xs:element name="other" type="xs:int"/>
    <xs:element name="third" type="xs:int"/>
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element ref="t:other"/><xs:element ref="t:third"/><xs:element ref="t:h"/>
    </xs:sequence></xs:complexType></xs:element>)",
                                "targetNamespace='urn:t' xmlns:t='urn:t'");
  auto set = parse_unresolved_set(base);
  const auto member = schema_text(
      "<xs:element name='m' substitutionGroup='t:h t:other t:third'/>",
      "targetNamespace='urn:m' xmlns:t='urn:t'");
  xb::expat_reader reader(member);
  set.add(xb::schema_parser().parse(reader));
  set.resolve();
  const auto g = grammar::compile(set);
  const std::string open = "<r xmlns='urn:t' xmlns:p='urn:m'><p:m>1</p:m>";
  CHECK(errors_with(g, open + "<p:m>2</p:m><h>3</h></r>").empty());
  CHECK_FALSE(errors_with(g, open + "<p:m>x</p:m><h>3</h></r>").empty());
  CHECK_FALSE(errors_with(g, open + "<p:m>2</p:m><p:m>3</p:m></r>").empty());
}

TEST_CASE("XSD QName and NOTATION use the namespaces of each value",
          "[validation][features]") {
  for (const std::string type : {"QName", "NOTATION"}) {
    const auto g = compile_body(
        R"(<xs:simpleType name="T"><xs:restriction base="xs:)" + type + R"(">
      <xs:enumeration xmlns:a="urn:x" value="a:name"/>
    </xs:restriction></xs:simpleType>
    <xs:element name="r" type="T" default="s:name"/>
    <xs:element name="f" type="xs:)" +
            type + R"(" fixed="s:name"/>
    <xs:element name="attr"><xs:complexType><xs:attribute name="v" type="xs:)" +
            type + R"(" fixed="s:name"/></xs:complexType></xs:element>)",
        "xmlns:s='urn:x'");
    CHECK(errors_with(g, "<r xmlns:b='urn:x'>b:name</r>").empty());
    CHECK_FALSE(errors_with(g, "<r xmlns:a='urn:y'>a:name</r>").empty());
    CHECK(errors_with(g, "<r xmlns:s='urn:y'/>").empty());
    CHECK(errors_with(g, "<f xmlns:b='urn:x'>b:name</f>").empty());
    CHECK_FALSE(errors_with(g, "<f xmlns:s='urn:y'>s:name</f>").empty());
    CHECK(errors_with(g, "<attr xmlns:b='urn:x' v='b:name'/>").empty());
    CHECK_FALSE(errors_with(g, "<attr xmlns:s='urn:y' v='s:name'/>").empty());
  }
}

TEST_CASE("XSD extension preserves both open-content wildcards",
          "[validation][features]") {
  const auto g = compile_body(R"(
    <xs:complexType name="B"><xs:openContent><xs:any namespace="urn:x" processContents="skip"/></xs:openContent></xs:complexType>
    <xs:complexType name="E"><xs:complexContent><xs:extension base="B">
      <xs:openContent><xs:any notNamespace="urn:x urn:y" processContents="skip"/></xs:openContent>
    </xs:extension></xs:complexContent></xs:complexType>
    <xs:element name="r" type="E"/>)");
  CHECK(errors_with(g, "<r><a xmlns='urn:x'/><b/></r>").empty());
  CHECK_FALSE(errors_with(g, "<r><a xmlns='urn:y'/></r>").empty());
}

TEST_CASE("XSD identity constraints check tuples within their owner",
          "[validation][features]") {
  const std::string start =
      R"(<xs:element name="r"><xs:complexType><xs:sequence>
    <xs:element name="row" minOccurs="0" maxOccurs="unbounded"><xs:complexType>
      <xs:attribute name="id" type="xs:int"/>
    </xs:complexType></xs:element>
    <xs:element name="ref" type="xs:int" minOccurs="0"/>
    </xs:sequence></xs:complexType>)";
  const std::string fields =
      R"(<xs:selector xpath="row"/><xs:field xpath="@id"/>)";
  const auto g =
      compile_body(start + "<xs:key name='k'>" + fields + R"(</xs:key>
    <xs:keyref name="fk" refer="k"><xs:selector xpath="ref"/><xs:field xpath="."/></xs:keyref>
    </xs:element>)");
  CHECK(errors_with(g, "<r><row id='01'/><ref>1</ref></r>").empty());
  CHECK_FALSE(errors_with(g, "<r><row id='1'/><ref>2</ref></r>").empty());
  CHECK_FALSE(errors_with(g, "<r><row/></r>").empty());
  CHECK_FALSE(errors_with(g, "<r><row id='1'/><row id='01'/></r>").empty());
  const auto u = compile_body(start + "<xs:unique name='u'>" + fields +
                              "</xs:unique></xs:element>");
  CHECK(errors_with(u, "<r><row/><row/></r>").empty());
  CHECK_FALSE(errors_with(u, "<r><row id='1'/><row id='1'/></r>").empty());
}

TEST_CASE("XSD assertions inspect simple values and element subtrees",
          "[validation][features]") {
  const auto g = compile_body(R"xml(
    <xs:simpleType name="P"><xs:restriction base="xs:int"><xs:assertion test="$value gt 0"/></xs:restriction></xs:simpleType>
    <xs:element name="r"><xs:complexType><xs:sequence><xs:element name="item" type="P" maxOccurs="unbounded"/></xs:sequence>
      <xs:attribute name="n" type="xs:int"/><xs:assert test="count(item) eq @n"/>
    </xs:complexType></xs:element>)xml");
  CHECK(errors_with(g, "<r n='2'><item>2</item><item>1</item></r>").empty());
  CHECK_FALSE(errors_with(g, "<r n='1'><item>0</item></r>").empty());
  CHECK_FALSE(errors_with(g, "<r n='2'><item>1</item></r>").empty());
}

TEST_CASE("XSD alternatives evaluate attribute expressions in document order",
          "[validation][features]") {
  const auto g = compile_body(cta_types + R"xml(<xs:element name="e" type="D">
     <xs:alternative test="exists(@kind) and @kind > 1" type="A"/>
     <xs:alternative test="@kind eq '1'" type="B"/>
   </xs:element>)xml");
  CHECK(errors_with(g, "<e kind='2'><x>1</x></e>").empty());
  CHECK(errors_with(g, "<e kind='1'><y/></e>").empty());
  CHECK(errors_with(g, "<e><z/></e>").empty());
  CHECK_FALSE(errors_with(g, "<e kind='2'><y/></e>").empty());
}

TEST_CASE("compiled grammar tables reproduce validation errors",
          "[validation][features]") {
  const auto g = compile_body(R"xml(
    <xs:simpleType name="N"><xs:restriction base="xs:int"><xs:minInclusive value="2"/><xs:pattern value="[0-9]+"/></xs:restriction></xs:simpleType>
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="x" type="N" maxOccurs="3"/>
      <xs:any namespace="##other" minOccurs="0" processContents="skip"/>
    </xs:sequence><xs:attribute name="a" type="xs:boolean" use="required"/>
    <xs:assert test="count(x) gt 0"/></xs:complexType></xs:element>)xml");
  const auto tables = g.tables();
  const auto loaded = grammar::from_trusted_tables(tables);
  CHECK(loaded.tables() == tables);
  for (const auto xml : {"<r/>", "<r a='true'><x>2</x></r>",
                         "<r a='bad'><x>1</x></r>", "<r a='1'><y/></r>"})
    CHECK(errors_with(g, xml) == errors_with(loaded, xml));
}

TEST_CASE(
    "XSD defaulted QName attributes retain schema bindings for assertions",
    "[validation][features]") {
  const auto g = compile_body(R"xml(
    <xs:simpleType name="Q"><xs:restriction base="xs:QName">
      <xs:enumeration xmlns:t="urn:t" value="t:x"/>
    </xs:restriction></xs:simpleType>
    <xs:element name="r"><xs:complexType>
      <xs:attribute name="a" type="Q" xmlns:p="urn:t" default="p:x"/>
      <xs:assert test="exists(@a)"/>
    </xs:complexType></xs:element>)xml");
  CHECK(errors_with(g, "<r xmlns:p='urn:other'/>").empty());
  CHECK_FALSE(errors_with(g, "<r xmlns:p='urn:other' a='p:x'/>").empty());
}

TEST_CASE("XSD elements exclude substitution by a final derivation",
          "[validation][features]") {
  const std::string body =
      R"(<xs:element name="m" type="xs:int" substitutionGroup="h"/>
    <xs:element name="h" type="xs:decimal" )";
  CHECK_NOTHROW(compile_body(body + "final='extension'/>"));
  CHECK_THROWS_AS(compile_body(body + "final='restriction'/>"),
                  std::invalid_argument);
}
