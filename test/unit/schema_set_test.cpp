#include "../../src/lib/xsd_builtin_names.hpp"

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/simple_type_checker.hpp>

#include <catch2/catch_test_macros.hpp>

#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace xb;

static const std::string xs_ns = "http://www.w3.org/2001/XMLSchema";

static schema
parse_xsd(const std::string& xml);

// True when a schema with one element of the type xs:<local> resolves.
static bool
resolves_builtin(const std::string& local) {
  schema_set ss;
  ss.add(parse_xsd(R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
                                   targetNamespace="urn:test">
                        <xs:element name="e" type="xs:)" +
                   local + R"("/></xs:schema>)"));
  try {
    ss.resolve();
    return true;
  } catch (const std::runtime_error&) { return false; }
}

static schema
parse_xsd(const std::string& xml) {
  expat_reader reader(xml);
  schema_parser parser;
  return parser.parse(reader);
}

// 1. Single schema — add, resolve, find types/elements by QName
TEST_CASE("schema_set: single schema lookup", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:simpleType name="SideType">
        <xs:restriction base="xs:string">
          <xs:enumeration value="Buy"/>
          <xs:enumeration value="Sell"/>
        </xs:restriction>
      </xs:simpleType>
      <xs:element name="order" type="xs:string"/>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto* st = ss.find_simple_type(qname("urn:test", "SideType"));
  REQUIRE(st != nullptr);
  CHECK(st->name() == qname("urn:test", "SideType"));
  CHECK(st->facets().enumeration.size() == 2);

  auto* elem = ss.find_element(qname("urn:test", "order"));
  REQUIRE(elem != nullptr);
  CHECK(elem->name() == qname("urn:test", "order"));

  CHECK(ss.find_simple_type(qname("urn:test", "NonExistent")) == nullptr);
  CHECK(ss.find_element(qname("urn:test", "NonExistent")) == nullptr);
}

// 2. Built-in XSD type references are not flagged as unresolved
TEST_CASE("schema_set: built-in XSD types resolve", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="name" type="xs:string"/>
      <xs:element name="count" type="xs:int"/>
      <xs:element name="price" type="xs:decimal"/>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  // Should not throw — xs:string, xs:int, xs:decimal are built-in
  CHECK_NOTHROW(ss.resolve());
}

// XSD 1.1 Part 2 adds anyAtomicType, dayTimeDuration, yearMonthDuration and
// dateTimeStamp.  A type reference, an attribute type and a restriction base
// can name them.
TEST_CASE("schema_set: the XSD 1.1 built-in types resolve", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="stamp" type="xs:dateTimeStamp"/>
      <xs:element name="any" type="xs:anyAtomicType"/>
      <xs:element name="pause">
        <xs:complexType>
          <xs:attribute name="length" type="xs:dayTimeDuration"/>
        </xs:complexType>
      </xs:element>
      <xs:simpleType name="Term">
        <xs:restriction base="xs:yearMonthDuration"/>
      </xs:simpleType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_NOTHROW(ss.resolve());
}

// Names that are near a built-in type name but are not one.  precisionDecimal
// was in a draft of XSD 1.1 and is not in the Recommendation.
static const std::vector<std::string> near_miss_names = {
    "anytype",   "AnyType",          "dateTimestamp",  "DayTimeDuration",
    "anyAtomic", "yearMonth",        "String",         "DateTime",
    "datetime",  "precisionDecimal", "anySimpleTypes", "Integer"};

// The built-in simple types of XSD 1.1 Part 2 (section 3): anySimpleType,
// anyAtomicType, the 19 primitive types, the 3 built-in list types and the
// 25 other derived types.  The table must hold exactly these names.
TEST_CASE("schema_set: the table holds the built-in simple types of XSD 1.1",
          "[schema_set]") {
  const std::set<std::string_view> xsd11 = {
      "anySimpleType", "anyAtomicType",
      // primitive
      "string", "boolean", "decimal", "float", "double", "duration", "dateTime",
      "time", "date", "gYearMonth", "gYear", "gMonthDay", "gDay", "gMonth",
      "hexBinary", "base64Binary", "anyURI", "QName", "NOTATION",
      // list
      "NMTOKENS", "IDREFS", "ENTITIES",
      // other derived
      "normalizedString", "token", "language", "NMTOKEN", "Name", "NCName",
      "ID", "IDREF", "ENTITY", "integer", "nonPositiveInteger",
      "negativeInteger", "long", "int", "short", "byte", "nonNegativeInteger",
      "unsignedLong", "unsignedInt", "unsignedShort", "unsignedByte",
      "positiveInteger", "yearMonthDuration", "dayTimeDuration",
      "dateTimeStamp"};
  REQUIRE(xsd11.size() == 49);
  const std::set<std::string_view> table(
      xb::detail::builtin_simple_type_names.begin(),
      xb::detail::builtin_simple_type_names.end());
  CHECK(table == xsd11);
  CHECK(table.size() == xb::detail::builtin_simple_type_names.size());
}

// resolve() accepts a reference to a name of xs exactly when the name is
// xs:anyType or a name of the table of built-in simple types.
TEST_CASE("schema_set: resolve accepts exactly the built-in type names",
          "[schema_set]") {
  for (const auto name : xb::detail::builtin_simple_type_names) {
    INFO(name);
    CHECK(resolves_builtin(std::string(name)));
  }
  CHECK(resolves_builtin("anyType"));
  for (const auto& name : near_miss_names) {
    INFO(name);
    CHECK_FALSE(resolves_builtin(name));
  }
}

// A built-in type name in another namespace, or in no namespace, is not a
// built-in type.
TEST_CASE("schema_set: a built-in name in another namespace does not resolve",
          "[schema_set]") {
  for (const auto* reference : {"t:string", "t:anyType", "string"}) {
    INFO(reference);
    schema_set ss;
    ss.add(parse_xsd(std::string(R"(<xs:schema
        xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:t="urn:other"
        targetNamespace="urn:test"><xs:element name="e" type=")") +
                     reference + R"("/></xs:schema>)"));
    CHECK_THROWS_AS(ss.resolve(), std::runtime_error);
  }
}

// The schema set and the validator use one table, so they know the same
// built-in simple types.  xs:anyType is a complex type.
TEST_CASE("schema_set: the validator knows exactly the built-in simple types",
          "[schema_set]") {
  for (const auto name : xb::detail::builtin_simple_type_names) {
    INFO(name);
    CHECK(validation::is_builtin_simple_type(qname(xs_ns, std::string(name))));
    CHECK_FALSE(validation::is_builtin_simple_type(
        qname("urn:other", std::string(name))));
    CHECK_FALSE(
        validation::is_builtin_simple_type(qname("", std::string(name))));
  }
  CHECK_FALSE(validation::is_builtin_simple_type(qname(xs_ns, "anyType")));
  for (const auto& name : near_miss_names) {
    INFO(name);
    CHECK_FALSE(validation::is_builtin_simple_type(qname(xs_ns, name)));
  }
}

// 3. Unresolved type reference — resolve() throws
TEST_CASE("schema_set: unresolved type reference throws", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="foo" type="tns:MissingType"/>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_THROWS_AS(ss.resolve(), std::runtime_error);
}

// 4. Unresolved element reference — resolve() throws
TEST_CASE("schema_set: unresolved element reference throws", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="RefType">
        <xs:sequence>
          <xs:element ref="tns:missingElement"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_THROWS_AS(ss.resolve(), std::runtime_error);
}

// 5. Two schemas, cross-namespace reference
TEST_CASE("schema_set: cross-namespace reference", "[schema_set]") {
  auto s1 = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:types">
      <xs:simpleType name="NameType">
        <xs:restriction base="xs:string"/>
      </xs:simpleType>
    </xs:schema>
  )");

  auto s2 = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:main" xmlns:t="urn:types">
      <xs:import namespace="urn:types"/>
      <xs:element name="person" type="t:NameType"/>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  CHECK_NOTHROW(ss.resolve());

  auto* st = ss.find_simple_type(qname("urn:types", "NameType"));
  REQUIRE(st != nullptr);
}

// 6. Duplicate type name — resolve() throws
TEST_CASE("schema_set: duplicate type name throws", "[schema_set]") {
  auto s1 = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="Dup">
        <xs:restriction base="xs:string"/>
      </xs:simpleType>
    </xs:schema>
  )");

  auto s2 = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="Dup">
        <xs:restriction base="xs:int"/>
      </xs:simpleType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  CHECK_THROWS_AS(ss.resolve(), std::runtime_error);
}

// 7. End-to-end: parse two .xsd strings, add to schema_set, resolve, find
TEST_CASE("schema_set: end-to-end with parser", "[schema_set]") {
  auto types_schema = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:types" xmlns:t="urn:types">
      <xs:simpleType name="CurrencyType">
        <xs:restriction base="xs:string">
          <xs:enumeration value="USD"/>
          <xs:enumeration value="EUR"/>
          <xs:enumeration value="GBP"/>
        </xs:restriction>
      </xs:simpleType>
      <xs:complexType name="MoneyType">
        <xs:simpleContent>
          <xs:extension base="xs:decimal">
            <xs:attribute name="currency" type="t:CurrencyType" use="required"/>
          </xs:extension>
        </xs:simpleContent>
      </xs:complexType>
    </xs:schema>
  )");

  auto main_schema = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:orders" xmlns:t="urn:types">
      <xs:import namespace="urn:types"/>
      <xs:element name="price" type="t:MoneyType"/>
      <xs:element name="total" type="t:MoneyType"/>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(types_schema));
  ss.add(std::move(main_schema));
  CHECK_NOTHROW(ss.resolve());

  // Find types from the types schema
  auto* ct = ss.find_complex_type(qname("urn:types", "MoneyType"));
  REQUIRE(ct != nullptr);
  CHECK(ct->content().kind == content_kind::simple);

  // Find elements from the main schema
  auto* price = ss.find_element(qname("urn:orders", "price"));
  REQUIRE(price != nullptr);
  CHECK(price->type_name() == qname("urn:types", "MoneyType"));

  auto* total = ss.find_element(qname("urn:orders", "total"));
  REQUIRE(total != nullptr);
}

// Complex type lookup
TEST_CASE("schema_set: find complex type", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="PersonType">
        <xs:sequence>
          <xs:element name="name" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto* ct = ss.find_complex_type(qname("urn:test", "PersonType"));
  REQUIRE(ct != nullptr);
  CHECK(ct->name() == qname("urn:test", "PersonType"));
}

// Model group def and attribute group def lookups
TEST_CASE("schema_set: find model group def", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:group name="PersonGroup">
        <xs:sequence>
          <xs:element name="first" type="xs:string"/>
        </xs:sequence>
      </xs:group>
      <xs:complexType name="UseGroup">
        <xs:sequence>
          <xs:group ref="tns:PersonGroup"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_NOTHROW(ss.resolve());

  auto* g = ss.find_model_group_def(qname("urn:test", "PersonGroup"));
  REQUIRE(g != nullptr);
}

TEST_CASE("schema_set: find attribute group def", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:attributeGroup name="CommonAttrs">
        <xs:attribute name="id" type="xs:ID"/>
      </xs:attributeGroup>
      <xs:complexType name="UseAttrs">
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
        <xs:attributeGroup ref="tns:CommonAttrs"/>
      </xs:complexType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_NOTHROW(ss.resolve());

  auto* ag = ss.find_attribute_group_def(qname("urn:test", "CommonAttrs"));
  REQUIRE(ag != nullptr);
}

// Unresolved group ref
TEST_CASE("schema_set: unresolved group ref throws", "[schema_set]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="BadType">
        <xs:sequence>
          <xs:group ref="tns:MissingGroup"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  schema_set ss;
  ss.add(std::move(s));
  CHECK_THROWS_AS(ss.resolve(), std::runtime_error);
}
