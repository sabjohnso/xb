#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/xsd_writer.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <rapidcheck.h>

#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace xb;

#ifndef XB_SCHEMA_DIR
#error "XB_SCHEMA_DIR must be defined"
#endif

#define STRINGIFY_IMPL(x) #x
#define STRINGIFY(x) STRINGIFY_IMPL(x)

static const std::string xs_ns = "http://www.w3.org/2001/XMLSchema";

static schema
parse_xsd(const std::string& xml) {
  expat_reader reader(xml);
  schema_parser parser;
  return parser.parse(reader);
}

// These tests inspect the component index used by schema consumers.
static schema
indexed_xsd(const std::string& xml) {
  schema_set ss;
  ss.add(parse_xsd(xml));
  return std::move(ss.schemas().front());
}

// 1. Empty schema
TEST_CASE("schema_parser: empty schema", "[schema_parser]") {
  auto s =
      parse_xsd(R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"/>)");
  CHECK(s.target_namespace().empty());
  CHECK(s.simple_types().empty());
  CHECK(s.complex_types().empty());
  CHECK(s.elements().empty());
}

// 2. Schema with targetNamespace
TEST_CASE("schema_parser: schema with targetNamespace", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
    </xs:schema>
  )");
  CHECK(s.target_namespace() == "urn:test");
}

// 3. Global element declaration
TEST_CASE("schema_parser: global element declaration", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="foo" type="xs:string"/>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  CHECK(s.elements()[0].name() == qname("urn:test", "foo"));
  CHECK(s.elements()[0].type_name() == qname(xs_ns, "string"));
}

// 4. Global attribute declaration
TEST_CASE("schema_parser: global attribute declaration", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
      <xs:attribute name="version" type="xs:string"/>
    </xs:schema>
  )");
  REQUIRE(s.attributes().size() == 1);
  CHECK(s.attributes()[0].name() == qname("", "version"));
  CHECK(s.attributes()[0].type_name() == qname(xs_ns, "string"));
}

// 5. Simple type with enumeration restriction
TEST_CASE("schema_parser: simple type with enumeration", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:simpleType name="SideType">
        <xs:restriction base="xs:string">
          <xs:enumeration value="Buy"/>
          <xs:enumeration value="Sell"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& st = s.simple_types()[0];
  CHECK(st.name() == qname("urn:test", "SideType"));
  CHECK(st.variety() == simple_type_variety::atomic);
  CHECK(st.base_type_name() == qname(xs_ns, "string"));
  REQUIRE(st.facets().enumeration.size() == 2);
  CHECK(st.facets().enumeration[0] == "Buy");
  CHECK(st.facets().enumeration[1] == "Sell");
}

// 6. Simple type with numeric facets
TEST_CASE("schema_parser: simple type with numeric facets", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="PriceType">
        <xs:restriction base="xs:decimal">
          <xs:minInclusive value="0"/>
          <xs:maxInclusive value="999999.99"/>
          <xs:totalDigits value="8"/>
          <xs:fractionDigits value="2"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& f = s.simple_types()[0].facets();
  CHECK(f.min_inclusive.value() == "0");
  CHECK(f.max_inclusive.value() == "999999.99");
  CHECK(f.total_digits.value() == 8);
  CHECK(f.fraction_digits.value() == 2);
}

// 7. Simple type list
TEST_CASE("schema_parser: simple type list", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="IntList">
        <xs:list itemType="xs:integer"/>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& st = s.simple_types()[0];
  CHECK(st.variety() == simple_type_variety::list);
  REQUIRE(st.item_type_name().has_value());
  CHECK(st.item_type_name().value() == qname(xs_ns, "integer"));
}

// 8. Simple type union
TEST_CASE("schema_parser: simple type union", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="StringOrInt">
        <xs:union memberTypes="xs:string xs:int"/>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& st = s.simple_types()[0];
  CHECK(st.variety() == simple_type_variety::union_type);
  REQUIRE(st.member_type_names().size() == 2);
  CHECK(st.member_type_names()[0] == qname(xs_ns, "string"));
  CHECK(st.member_type_names()[1] == qname(xs_ns, "int"));
}

// 9. Complex type with sequence of elements
TEST_CASE("schema_parser: complex type with sequence", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="PersonType">
        <xs:sequence>
          <xs:element name="name" type="xs:string"/>
          <xs:element name="age" type="xs:int"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  CHECK(ct.name() == qname("urn:test", "PersonType"));
  CHECK(ct.content().kind == content_kind::element_only);

  const auto& cc = std::get<complex_content>(ct.content().detail);
  REQUIRE(cc.content_model.has_value());
  CHECK(cc.content_model->compositor() == compositor_kind::sequence);
  REQUIRE(cc.content_model->particles().size() == 2);
}

// 10. Complex type with choice
TEST_CASE("schema_parser: complex type with choice", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="PaymentType">
        <xs:choice>
          <xs:element name="cash" type="xs:decimal"/>
          <xs:element name="card" type="xs:string"/>
        </xs:choice>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  CHECK(cc.content_model->compositor() == compositor_kind::choice);
  CHECK(cc.content_model->particles().size() == 2);
}

// 11. Complex type with all
TEST_CASE("schema_parser: complex type with all", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="AllType">
        <xs:all>
          <xs:element name="x" type="xs:string"/>
          <xs:element name="y" type="xs:string"/>
        </xs:all>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  CHECK(cc.content_model->compositor() == compositor_kind::all);
}

// 12. Complex type with attributes
TEST_CASE("schema_parser: complex type with attributes", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="ItemType">
        <xs:sequence>
          <xs:element name="name" type="xs:string"/>
        </xs:sequence>
        <xs:attribute name="id" type="xs:string" use="required"/>
        <xs:attribute name="lang" type="xs:language"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.attributes().size() == 2);
  CHECK(ct.attributes()[0].name == qname("", "id"));
  CHECK(ct.attributes()[0].required);
  CHECK(ct.attributes()[1].name == qname("", "lang"));
  CHECK_FALSE(ct.attributes()[1].required);
}

// 13. Complex type with simpleContent/extension
TEST_CASE("schema_parser: complex type with simpleContent extension",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="PriceType">
        <xs:simpleContent>
          <xs:extension base="xs:decimal">
            <xs:attribute name="currency" type="xs:string" use="required"/>
          </xs:extension>
        </xs:simpleContent>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  CHECK(ct.content().kind == content_kind::simple);

  const auto& sc = std::get<simple_content>(ct.content().detail);
  CHECK(sc.base_type_name == qname(xs_ns, "decimal"));
  CHECK(sc.derivation == derivation_method::extension);

  REQUIRE(ct.attributes().size() == 1);
  CHECK(ct.attributes()[0].name == qname("", "currency"));
  CHECK(ct.attributes()[0].required);
}

// 14. Complex type with complexContent/extension
TEST_CASE("schema_parser: complex type with complexContent extension",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="ExtendedType">
        <xs:complexContent>
          <xs:extension base="tns:BaseType">
            <xs:sequence>
              <xs:element name="extra" type="xs:string"/>
            </xs:sequence>
          </xs:extension>
        </xs:complexContent>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  CHECK(ct.content().kind == content_kind::element_only);

  const auto& cc = std::get<complex_content>(ct.content().detail);
  CHECK(cc.base_type_name == qname("urn:test", "BaseType"));
  CHECK(cc.derivation == derivation_method::extension);
  REQUIRE(cc.content_model.has_value());
}

// 15. Complex type with complexContent/restriction
TEST_CASE("schema_parser: complex type with complexContent restriction",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="RestrictedType">
        <xs:complexContent>
          <xs:restriction base="tns:BaseType">
            <xs:sequence>
              <xs:element name="name" type="xs:string"/>
            </xs:sequence>
          </xs:restriction>
        </xs:complexContent>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  CHECK(cc.derivation == derivation_method::restriction);
}

// 16. Named model group (xs:group)
TEST_CASE("schema_parser: named model group", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:group name="PersonGroup">
        <xs:sequence>
          <xs:element name="first" type="xs:string"/>
          <xs:element name="last" type="xs:string"/>
        </xs:sequence>
      </xs:group>
    </xs:schema>
  )");
  REQUIRE(s.model_group_defs().size() == 1);
  const auto& g = s.model_group_defs()[0];
  CHECK(g.name() == qname("urn:test", "PersonGroup"));
  CHECK(g.group().compositor() == compositor_kind::sequence);
  CHECK(g.group().particles().size() == 2);
}

// 17. Named attribute group
TEST_CASE("schema_parser: named attribute group", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:attributeGroup name="CommonAttrs">
        <xs:attribute name="id" type="xs:ID"/>
        <xs:attribute name="lang" type="xs:language"/>
      </xs:attributeGroup>
    </xs:schema>
  )");
  REQUIRE(s.attribute_group_defs().size() == 1);
  const auto& ag = s.attribute_group_defs()[0];
  CHECK(ag.name() == qname("urn:test", "CommonAttrs"));
  REQUIRE(ag.attributes().size() == 2);
}

// 18. Nested compositors (sequence containing choice)
TEST_CASE("schema_parser: nested compositors", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="NestedType">
        <xs:sequence>
          <xs:element name="header" type="xs:string"/>
          <xs:choice>
            <xs:element name="optA" type="xs:string"/>
            <xs:element name="optB" type="xs:int"/>
          </xs:choice>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  CHECK(cc.content_model->compositor() == compositor_kind::sequence);
  REQUIRE(cc.content_model->particles().size() == 2);

  // Second particle should be a nested model_group (choice)
  const auto& second = cc.content_model->particles()[1];
  REQUIRE(std::holds_alternative<std::unique_ptr<model_group>>(second.term));
  const auto& nested = std::get<std::unique_ptr<model_group>>(second.term);
  CHECK(nested->compositor() == compositor_kind::choice);
  CHECK(nested->particles().size() == 2);
}

// 19. Occurrence constraints
TEST_CASE("schema_parser: occurrence constraints", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="ListType">
        <xs:sequence>
          <xs:element name="item" type="xs:string"
                      minOccurs="0" maxOccurs="unbounded"/>
          <xs:element name="footer" type="xs:string"
                      minOccurs="0" maxOccurs="1"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  const auto& particles = cc.content_model->particles();
  REQUIRE(particles.size() == 2);

  CHECK(particles[0].occurs.min_occurs == 0);
  CHECK(particles[0].occurs.is_unbounded());

  CHECK(particles[1].occurs.min_occurs == 0);
  CHECK(particles[1].occurs.max_occurs == 1);
}

// 20. xs:any wildcard
TEST_CASE("schema_parser: xs:any wildcard", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="OpenType">
        <xs:sequence>
          <xs:any namespace="##other" processContents="lax"
                  minOccurs="0" maxOccurs="unbounded"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  const auto& particles = cc.content_model->particles();
  REQUIRE(particles.size() == 1);

  REQUIRE(std::holds_alternative<wildcard>(particles[0].term));
  const auto& w = std::get<wildcard>(particles[0].term);
  CHECK(w.ns_constraint == wildcard_ns_constraint::other);
  CHECK(w.process == process_contents::lax);
  CHECK(particles[0].occurs.min_occurs == 0);
  CHECK(particles[0].occurs.is_unbounded());
}

// 21. xs:anyAttribute
TEST_CASE("schema_parser: xs:anyAttribute", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="FlexType">
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
        <xs:anyAttribute namespace="##any" processContents="skip"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.attribute_wildcard().has_value());
  CHECK(ct.attribute_wildcard()->ns_constraint == wildcard_ns_constraint::any);
  CHECK(ct.attribute_wildcard()->process == process_contents::skip);
}

// 22. xs:import declarations
TEST_CASE("schema_parser: xs:import", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:import namespace="urn:other" schemaLocation="other.xsd"/>
    </xs:schema>
  )");
  REQUIRE(s.imports().size() == 1);
  CHECK(s.imports()[0].namespace_uri == "urn:other");
  CHECK(s.imports()[0].schema_location == "other.xsd");
}

// 23. xs:include declarations
TEST_CASE("schema_parser: xs:include", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:include schemaLocation="types.xsd"/>
    </xs:schema>
  )");
  REQUIRE(s.includes().size() == 1);
  CHECK(s.includes()[0].schema_location == "types.xsd");
}

// 24. Element with ref attribute
TEST_CASE("schema_parser: element with ref in compositor", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="RefType">
        <xs:sequence>
          <xs:element ref="tns:someElement"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  const auto& particles = cc.content_model->particles();
  REQUIRE(particles.size() == 1);
  REQUIRE(std::holds_alternative<element_ref>(particles[0].term));
  CHECK(std::get<element_ref>(particles[0].term).ref ==
        qname("urn:test", "someElement"));
}

// 25. Group ref inside a compositor
TEST_CASE("schema_parser: group ref in compositor", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="GroupRefType">
        <xs:sequence>
          <xs:group ref="tns:PersonGroup"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  const auto& particles = cc.content_model->particles();
  REQUIRE(particles.size() == 1);
  REQUIRE(std::holds_alternative<group_ref>(particles[0].term));
  CHECK(std::get<group_ref>(particles[0].term).ref ==
        qname("urn:test", "PersonGroup"));
}

// 26. Attribute group ref
TEST_CASE("schema_parser: attribute group ref", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="WithGroupRef">
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
        <xs:attributeGroup ref="tns:CommonAttrs"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.attribute_group_refs().size() == 1);
  CHECK(ct.attribute_group_refs()[0].ref == qname("urn:test", "CommonAttrs"));
}

// 27. Anonymous types
TEST_CASE("schema_parser: anonymous complex type on element",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="order">
        <xs:complexType>
          <xs:sequence>
            <xs:element name="item" type="xs:string"/>
          </xs:sequence>
        </xs:complexType>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  const auto& e = s.elements().front();
  CHECK(e.type_name() == qname{});
  CHECK(s.complex_types().empty());
  REQUIRE(e.definition().complex());
  CHECK(e.definition().complex()->name() == qname{});
  CHECK(e.definition().complex()->anonymous());
}

TEST_CASE("schema_parser: anonymous simple type on element",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="status">
        <xs:simpleType>
          <xs:restriction base="xs:string">
            <xs:enumeration value="active"/>
            <xs:enumeration value="inactive"/>
          </xs:restriction>
        </xs:simpleType>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  const auto& e = s.elements().front();
  CHECK(e.type_name() == qname{});
  CHECK(s.simple_types().empty());
  REQUIRE(e.definition().simple());
  CHECK(e.definition().simple()->name() == qname{});
  CHECK(e.definition().simple()->anonymous());
}

// 28. Nillable and abstract elements
TEST_CASE("schema_parser: nillable and abstract elements", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="nilElem" type="xs:string" nillable="true"/>
      <xs:element name="absElem" type="xs:string" abstract="true"/>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 2);
  CHECK(s.elements()[0].nillable());
  CHECK_FALSE(s.elements()[0].abstract());
  CHECK_FALSE(s.elements()[1].nillable());
  CHECK(s.elements()[1].abstract());
}

// 29. Substitution group
TEST_CASE("schema_parser: substitution group", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="special" type="xs:string"
                  substitutionGroup="tns:base"/>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  REQUIRE(s.elements()[0].substitution_group().has_value());
  CHECK(s.elements()[0].substitution_group().value() ==
        qname("urn:test", "base"));
}

// 30. Default and fixed values
TEST_CASE("schema_parser: default and fixed values", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="status" type="xs:string" default="active"/>
      <xs:element name="version" type="xs:string" fixed="1.0"/>
      <xs:attribute name="lang" type="xs:language" default="en"/>
      <xs:attribute name="encoding" type="xs:string" fixed="UTF-8"/>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 2);
  CHECK(s.elements()[0].default_value().value() == "active");
  CHECK_FALSE(s.elements()[0].fixed_value().has_value());
  CHECK(s.elements()[1].fixed_value().value() == "1.0");
  CHECK_FALSE(s.elements()[1].default_value().has_value());

  REQUIRE(s.attributes().size() == 2);
  CHECK(s.attributes()[0].default_value().value() == "en");
  CHECK(s.attributes()[1].fixed_value().value() == "UTF-8");
}

// 31. Smoke test: parse xb-typemap.xsd from disk
TEST_CASE("schema_parser: parse xb-typemap.xsd from disk", "[schema_parser]") {
  // Read the file into a string
  std::string path = STRINGIFY(XB_SCHEMA_DIR) "/xb-typemap.xsd";
  std::FILE* f = std::fopen(path.c_str(), "r");
  REQUIRE(f != nullptr);
  std::fseek(f, 0, SEEK_END);
  auto size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  std::string content(static_cast<std::size_t>(size), '\0');
  auto bytes_read = std::fread(content.data(), 1, content.size(), f);
  content.resize(bytes_read);
  std::fclose(f);

  auto s = parse_xsd(content);

  // xb-typemap.xsd defines a typemap schema - verify basic structure
  CHECK_FALSE(s.target_namespace().empty());
  // Should have at least one element or complex type
  CHECK((!s.elements().empty() || !s.complex_types().empty()));
}

// Additional facets
TEST_CASE("schema_parser: simple type with pattern facet", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="PhoneType">
        <xs:restriction base="xs:string">
          <xs:pattern value="\d{3}-\d{4}"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  CHECK(s.simple_types()[0].facets().patterns ==
        std::vector<std::string>{"\\d{3}-\\d{4}"});
}

TEST_CASE("schema_parser: simple type with length facets", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="Code">
        <xs:restriction base="xs:string">
          <xs:minLength value="1"/>
          <xs:maxLength value="10"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& f = s.simple_types()[0].facets();
  CHECK(f.min_length.value() == 1);
  CHECK(f.max_length.value() == 10);
}

TEST_CASE("schema_parser: simple type with exclusive bounds",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="RangeType">
        <xs:restriction base="xs:int">
          <xs:minExclusive value="0"/>
          <xs:maxExclusive value="100"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& f = s.simple_types()[0].facets();
  CHECK(f.min_exclusive.value() == "0");
  CHECK(f.max_exclusive.value() == "100");
}

// Complex type with attribute default/fixed
TEST_CASE("schema_parser: complex type attribute with default/fixed",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="ConfigType">
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
        <xs:attribute name="version" type="xs:string" default="1.0"/>
        <xs:attribute name="encoding" type="xs:string" fixed="UTF-8"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  REQUIRE(s.complex_types()[0].attributes().size() == 2);
  CHECK(s.complex_types()[0].attributes()[0].default_value.value() == "1.0");
  CHECK(s.complex_types()[0].attributes()[1].fixed_value.value() == "UTF-8");
}

// ===== XSD 1.1: Open Content =====

TEST_CASE("schema_parser: openContent interleave mode", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="FlexType">
        <xs:openContent mode="interleave">
          <xs:any namespace="##other" processContents="lax"/>
        </xs:openContent>
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.open_content_value().has_value());
  CHECK(ct.open_content_value()->mode == open_content_mode::interleave);
  CHECK(ct.open_content_value()->wc.ns_constraint ==
        wildcard_ns_constraint::other);
  CHECK(ct.open_content_value()->wc.process == process_contents::lax);
}

TEST_CASE("schema_parser: openContent suffix mode", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="SuffixType">
        <xs:openContent mode="suffix">
          <xs:any processContents="skip"/>
        </xs:openContent>
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.open_content_value().has_value());
  CHECK(ct.open_content_value()->mode == open_content_mode::suffix);
  CHECK(ct.open_content_value()->wc.process == process_contents::skip);
}

TEST_CASE("schema_parser: openContent none mode", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="ClosedType">
        <xs:openContent mode="none"/>
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.open_content_value().has_value());
  CHECK(ct.open_content_value()->mode == open_content_mode::none);
}

TEST_CASE("schema_parser: openContent default mode is interleave",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="DefaultMode">
        <xs:openContent>
          <xs:any/>
        </xs:openContent>
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.open_content_value().has_value());
  CHECK(ct.open_content_value()->mode == open_content_mode::interleave);
}

TEST_CASE("schema_parser: defaultOpenContent at schema level",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:defaultOpenContent>
        <xs:any namespace="##other" processContents="lax"/>
      </xs:defaultOpenContent>
      <xs:complexType name="MyType">
        <xs:sequence>
          <xs:element name="data" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.default_open_content().has_value());
  CHECK(s.default_open_content()->mode == open_content_mode::interleave);
  CHECK(s.default_open_content()->wc.ns_constraint ==
        wildcard_ns_constraint::other);
  CHECK(s.default_open_content()->wc.process == process_contents::lax);
  CHECK_FALSE(s.default_open_content_applies_to_empty());
}

TEST_CASE("schema_parser: defaultOpenContent appliesToEmpty=true",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:defaultOpenContent appliesToEmpty="true">
        <xs:any/>
      </xs:defaultOpenContent>
    </xs:schema>
  )");
  REQUIRE(s.default_open_content().has_value());
  CHECK(s.default_open_content_applies_to_empty());
}

TEST_CASE("schema_parser: defaultOpenContent suffix mode", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:defaultOpenContent mode="suffix">
        <xs:any/>
      </xs:defaultOpenContent>
    </xs:schema>
  )");
  REQUIRE(s.default_open_content().has_value());
  CHECK(s.default_open_content()->mode == open_content_mode::suffix);
}

// ===== XSD 1.1: Conditional Type Assignment =====

TEST_CASE("schema_parser: global element with xs:alternative children",
          "[schema_parser][cta]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="vehicle" type="tns:vehicleType">
        <xs:alternative test="@kind = 'car'" type="tns:carType"/>
        <xs:alternative test="@kind = 'truck'" type="tns:truckType"/>
        <xs:alternative type="tns:vehicleType"/>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  const auto& elem = s.elements()[0];
  CHECK(elem.name() == qname("urn:test", "vehicle"));
  CHECK(elem.type_name() == qname("urn:test", "vehicleType"));

  REQUIRE(elem.type_alternatives().size() == 3);
  CHECK(elem.type_alternatives()[0].test.value() == "@kind = 'car'");
  CHECK(elem.type_alternatives()[0].type_name == qname("urn:test", "carType"));
  CHECK(elem.type_alternatives()[1].test.value() == "@kind = 'truck'");
  CHECK(elem.type_alternatives()[1].type_name ==
        qname("urn:test", "truckType"));
  CHECK_FALSE(elem.type_alternatives()[2].test.has_value());
  CHECK(elem.type_alternatives()[2].type_name ==
        qname("urn:test", "vehicleType"));
}

TEST_CASE("schema_parser: inline element with xs:alternative children",
          "[schema_parser][cta]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="ContainerType">
        <xs:sequence>
          <xs:element name="item" type="tns:baseType">
            <xs:alternative test="@kind = 'a'" type="tns:aType"/>
            <xs:alternative test="@kind = 'b'" type="tns:bType"/>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  REQUIRE(cc.content_model->particles().size() == 1);

  const auto& ed =
      std::get<element_decl>(cc.content_model->particles()[0].term);
  REQUIRE(ed.type_alternatives().size() == 2);
  CHECK(ed.type_alternatives()[0].test.value() == "@kind = 'a'");
  CHECK(ed.type_alternatives()[0].type_name == qname("urn:test", "aType"));
  CHECK(ed.type_alternatives()[1].test.value() == "@kind = 'b'");
  CHECK(ed.type_alternatives()[1].type_name == qname("urn:test", "bType"));
}

TEST_CASE("schema_parser: element without alternatives has empty vector",
          "[schema_parser][cta]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:element name="simple" type="xs:string"/>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  CHECK(s.elements()[0].type_alternatives().empty());
}

TEST_CASE(
    "schema_parser: xs:alternative without type or inline child is skipped",
    "[schema_parser][cta]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="vehicle" type="tns:vehicleType">
        <xs:alternative test="@kind = 'car'"/>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  // No type attribute and no inline type child — alternative is not recorded
  CHECK(s.elements()[0].type_alternatives().empty());
}

// ===== XSD 1.1: Assertions =====

TEST_CASE("schema_parser: complexType with xs:assert",
          "[schema_parser][assertion]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="DateRange">
        <xs:sequence>
          <xs:element name="start" type="xs:date"/>
          <xs:element name="end" type="xs:date"/>
        </xs:sequence>
        <xs:assert test="end >= start"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.assertions().size() == 1);
  CHECK(ct.assertions()[0].test == "end >= start");
}

TEST_CASE("schema_parser: complexType with multiple xs:assert",
          "[schema_parser][assertion]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="ValidRange">
        <xs:sequence>
          <xs:element name="min" type="xs:int"/>
          <xs:element name="max" type="xs:int"/>
        </xs:sequence>
        <xs:assert test="max >= min"/>
        <xs:assert test="min >= 0"/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.assertions().size() == 2);
  CHECK(ct.assertions()[0].test == "max >= min");
  CHECK(ct.assertions()[1].test == "min >= 0");
}

TEST_CASE("schema_parser: simpleType with xs:assertion in restriction",
          "[schema_parser][assertion]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="PositiveInt">
        <xs:restriction base="xs:integer">
          <xs:assertion test="$value > 0"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  const auto& st = s.simple_types()[0];
  REQUIRE(st.assertions().size() == 1);
  CHECK(st.assertions()[0].test == "$value > 0");
}

TEST_CASE("schema_parser: xs:assert with no test attribute throws",
          "[schema_parser][assertion]") {
  CHECK_THROWS_AS(parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="Bad">
        <xs:sequence>
          <xs:element name="x" type="xs:int"/>
        </xs:sequence>
        <xs:assert/>
      </xs:complexType>
    </xs:schema>
  )"),
                  std::runtime_error);
}

TEST_CASE("schema_parser: complexType without assertions has empty vector",
          "[schema_parser][assertion]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="Plain">
        <xs:sequence>
          <xs:element name="x" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  CHECK(s.complex_types()[0].assertions().empty());
}

TEST_CASE("schema_parser: default alternative has nullopt test",
          "[schema_parser][cta]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:element name="thing" type="tns:baseType">
        <xs:alternative test="@x = '1'" type="tns:xType"/>
        <xs:alternative type="tns:baseType"/>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  REQUIRE(s.elements()[0].type_alternatives().size() == 2);
  CHECK(s.elements()[0].type_alternatives()[0].test.has_value());
  CHECK_FALSE(s.elements()[0].type_alternatives()[1].test.has_value());
}

// Unqualified type reference resolves against default namespace
TEST_CASE("schema_parser: unqualified type base resolves to default namespace",
          "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               xmlns="urn:test"
               targetNamespace="urn:test">
      <xs:simpleType name="char">
        <xs:restriction base="xs:string">
          <xs:pattern value=".{1}"/>
        </xs:restriction>
      </xs:simpleType>
      <xs:simpleType name="Side_t">
        <xs:restriction base="char">
          <xs:enumeration value="1"/>
          <xs:enumeration value="2"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 2);
  // Side_t's base should be {urn:test}char, not {""}char
  auto& side = s.simple_types()[1];
  CHECK(side.name().local_name() == "Side_t");
  CHECK(side.base_type_name().namespace_uri() == "urn:test");
  CHECK(side.base_type_name().local_name() == "char");
}

// --- Group 4: Annotation parsing ---

TEST_CASE("schema_parser: complex type annotation", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:complexType name="Person">
        <xs:annotation>
          <xs:documentation>A person record.</xs:documentation>
        </xs:annotation>
        <xs:sequence>
          <xs:element name="name" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  auto& ct = s.complex_types()[0];
  REQUIRE(ct.doc_annotation().has_value());
  CHECK(ct.doc_annotation()->documentation == "A person record.");
}

TEST_CASE("schema_parser: simple type annotation", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:simpleType name="Color">
        <xs:annotation>
          <xs:documentation>Color enumeration.</xs:documentation>
        </xs:annotation>
        <xs:restriction base="xs:string">
          <xs:enumeration value="red"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");
  REQUIRE(s.simple_types().size() == 1);
  auto& st = s.simple_types()[0];
  REQUIRE(st.doc_annotation().has_value());
  CHECK(st.doc_annotation()->documentation == "Color enumeration.");
}

TEST_CASE("schema_parser: element annotation", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:element name="order" type="xs:string">
        <xs:annotation>
          <xs:documentation>The order element.</xs:documentation>
        </xs:annotation>
      </xs:element>
    </xs:schema>
  )");
  REQUIRE(s.elements().size() == 1);
  auto& elem = s.elements()[0];
  REQUIRE(elem.doc_annotation().has_value());
  CHECK(elem.doc_annotation()->documentation == "The order element.");
}

TEST_CASE("schema_parser: no annotation", "[schema_parser]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:complexType name="Empty">
        <xs:sequence/>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  CHECK(!s.complex_types()[0].doc_annotation().has_value());
}

// ---------------------------------------------------------------------------
// Anonymous component identities
// ---------------------------------------------------------------------------

TEST_CASE("schema_parser: identical anonymous types across complex types "
          "keep distinct identities",
          "[schema_parser]") {
  // Two complex types both have a "timestamp" element with identical
  // inline xs:simpleType restrictions. Both must resolve.
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:complexType name="AddOrder">
        <xs:sequence>
          <xs:element name="price" type="xs:unsignedInt"/>
          <xs:element name="timestamp">
            <xs:simpleType>
              <xs:restriction base="xs:unsignedLong">
                <xs:maxInclusive value="281474976710655"/>
              </xs:restriction>
            </xs:simpleType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
      <xs:complexType name="Trade">
        <xs:sequence>
          <xs:element name="amount" type="xs:unsignedInt"/>
          <xs:element name="timestamp">
            <xs:simpleType>
              <xs:restriction base="xs:unsignedLong">
                <xs:maxInclusive value="281474976710655"/>
              </xs:restriction>
            </xs:simpleType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  // Identical definitions remain distinct components.
  xb::schema_set ss;
  ss.add(std::move(s));
  CHECK_NOTHROW(ss.resolve());

  // Each element owns its type.
  auto* add_order = ss.find_complex_type(qname("urn:test", "AddOrder"));
  auto* trade = ss.find_complex_type(qname("urn:test", "Trade"));
  REQUIRE(add_order != nullptr);
  REQUIRE(trade != nullptr);

  CHECK(ss.find_simple_type(qname("urn:test", "timestamp_type")) == nullptr);
  CHECK(ss.schemas().front().simple_types().size() == 2);
}

TEST_CASE("schema_parser: different anonymous types with same element name "
          "get distinct names",
          "[schema_parser]") {
  // Two complex types both have a "value" element but with DIFFERENT
  // inline restrictions.  These must keep distinct identities.
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:t="urn:test">
      <xs:complexType name="TypeA">
        <xs:sequence>
          <xs:element name="value">
            <xs:simpleType>
              <xs:restriction base="xs:unsignedShort">
                <xs:maxInclusive value="4095"/>
              </xs:restriction>
            </xs:simpleType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
      <xs:complexType name="TypeB">
        <xs:sequence>
          <xs:element name="value">
            <xs:simpleType>
              <xs:restriction base="xs:unsignedInt">
                <xs:maxInclusive value="65535"/>
              </xs:restriction>
            </xs:simpleType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");

  xb::schema_set ss;
  ss.add(std::move(s));
  CHECK_NOTHROW(ss.resolve());
}

// ===== Inline anonymous type bugs (XSD bootstrap) =====

// Bug 1: xs:list with inline item type
TEST_CASE("schema_parser: list with inline item type",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="DerivationList">
        <xs:list>
          <xs:simpleType>
            <xs:restriction base="xs:NMTOKEN">
              <xs:enumeration value="extension"/>
              <xs:enumeration value="restriction"/>
            </xs:restriction>
          </xs:simpleType>
        </xs:list>
      </xs:simpleType>
    </xs:schema>
  )");

  REQUIRE(s.simple_types().size() >= 1);

  // Find the list type
  const simple_type* list_st = nullptr;
  for (const auto& st : s.simple_types()) {
    if (st.name().local_name() == "DerivationList") {
      list_st = &st;
      break;
    }
  }
  REQUIRE(list_st != nullptr);
  CHECK(list_st->variety() == simple_type_variety::list);
  CHECK_FALSE(list_st->item_type_name());
  REQUIRE(list_st->inline_types().size() == 1);
  const auto& item = list_st->inline_types().front();
  CHECK(item.name() == qname{});
  CHECK(item.variety() == simple_type_variety::atomic);
  CHECK(item.facets().enumeration ==
        std::vector<std::string>{"extension", "restriction"});
}

// Bug 2: xs:union with inline member types
TEST_CASE("schema_parser: union with inline member types",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="DerivationSet">
        <xs:union>
          <xs:simpleType>
            <xs:restriction base="xs:token">
              <xs:enumeration value="#all"/>
            </xs:restriction>
          </xs:simpleType>
          <xs:simpleType>
            <xs:restriction base="xs:NMTOKEN">
              <xs:enumeration value="extension"/>
              <xs:enumeration value="restriction"/>
            </xs:restriction>
          </xs:simpleType>
        </xs:union>
      </xs:simpleType>
    </xs:schema>
  )");

  REQUIRE(s.simple_types().size() >= 1);

  const simple_type* union_st = nullptr;
  for (const auto& st : s.simple_types()) {
    if (st.name().local_name() == "DerivationSet") {
      union_st = &st;
      break;
    }
  }
  REQUIRE(union_st != nullptr);
  CHECK(union_st->variety() == simple_type_variety::union_type);
  REQUIRE(union_st->inline_types().size() == 2);
}

// Bug 2b: xs:union with mixed memberTypes attribute and inline children
TEST_CASE("schema_parser: union with mixed attribute and inline members",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="MixedUnion">
        <xs:union memberTypes="xs:string">
          <xs:simpleType>
            <xs:restriction base="xs:int">
              <xs:minInclusive value="0"/>
            </xs:restriction>
          </xs:simpleType>
        </xs:union>
      </xs:simpleType>
    </xs:schema>
  )");

  REQUIRE(s.simple_types().size() >= 1);

  const simple_type* union_st = nullptr;
  for (const auto& st : s.simple_types()) {
    if (st.name().local_name() == "MixedUnion") {
      union_st = &st;
      break;
    }
  }
  REQUIRE(union_st != nullptr);
  CHECK(union_st->variety() == simple_type_variety::union_type);
  // Should have 2 members: xs:string from attribute + inline anonymous type
  REQUIRE(union_st->member_type_names().size() == 1);
  CHECK(union_st->inline_types().size() == 1);
  CHECK(union_st->member_type_names()[0] == qname(xs_ns, "string"));
}

// Bug 3: xs:restriction with inline base type
TEST_CASE("schema_parser: restriction with inline base type",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:simpleType name="QNameList1">
        <xs:restriction>
          <xs:simpleType>
            <xs:list itemType="xs:QName"/>
          </xs:simpleType>
          <xs:minLength value="1"/>
        </xs:restriction>
      </xs:simpleType>
    </xs:schema>
  )");

  REQUIRE(s.simple_types().size() >= 1);

  const simple_type* restr_st = nullptr;
  for (const auto& st : s.simple_types()) {
    if (st.name().local_name() == "QNameList1") {
      restr_st = &st;
      break;
    }
  }
  REQUIRE(restr_st != nullptr);
  CHECK(restr_st->variety() == simple_type_variety::atomic);
  CHECK(restr_st->base_type_name() == qname{});
  REQUIRE(restr_st->inline_types().size() == 1);
  CHECK(restr_st->inline_types()[0].variety() == simple_type_variety::list);
  CHECK(restr_st->facets().min_length.has_value());
  CHECK(restr_st->facets().min_length.value() == 1);
}

// Bug 4: xs:alternative with inline type
TEST_CASE("schema_parser: alternative with inline type",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="BasePayment">
        <xs:sequence>
          <xs:element name="amount" type="xs:decimal"/>
        </xs:sequence>
      </xs:complexType>
      <xs:element name="payment" type="tns:BasePayment">
        <xs:alternative test="@currency = 'EUR'">
          <xs:complexType>
            <xs:sequence>
              <xs:element name="amount" type="xs:decimal"/>
              <xs:element name="iban" type="xs:string"/>
            </xs:sequence>
          </xs:complexType>
        </xs:alternative>
      </xs:element>
    </xs:schema>
  )");

  REQUIRE(s.elements().size() == 1);
  const auto& elem = s.elements()[0];
  REQUIRE(elem.type_alternatives().size() == 1);
  CHECK(elem.type_alternatives()[0].type_name == qname{});
  CHECK(elem.type_alternatives()[0].definition.complex());
}

// Bug 5: xs:attribute with inline simple type
TEST_CASE("schema_parser: attribute with inline simple type in complex type",
          "[schema_parser][inline-anon]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test">
      <xs:complexType name="StyledElement">
        <xs:sequence>
          <xs:element name="content" type="xs:string"/>
        </xs:sequence>
        <xs:attribute name="align">
          <xs:simpleType>
            <xs:restriction base="xs:NMTOKEN">
              <xs:enumeration value="left"/>
              <xs:enumeration value="center"/>
              <xs:enumeration value="right"/>
            </xs:restriction>
          </xs:simpleType>
        </xs:attribute>
      </xs:complexType>
    </xs:schema>
  )");

  REQUIRE(s.complex_types().size() == 1);
  const auto& ct = s.complex_types()[0];
  REQUIRE(ct.attributes().size() == 1);
  CHECK(ct.attributes()[0].type_name == qname{});
  const auto* st = ct.attributes()[0].definition.simple();
  REQUIRE(st);
  CHECK(st->facets().enumeration.size() == 3);
}

// ===== Group ref inside complexContent extension =====

TEST_CASE("schema_parser: group ref inside complexContent extension",
          "[schema_parser][group-ref]") {
  auto s = parse_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:group name="MyGroup">
        <xs:sequence>
          <xs:element name="x" type="xs:string"/>
          <xs:element name="y" type="xs:int"/>
        </xs:sequence>
      </xs:group>
      <xs:complexType name="BaseType">
        <xs:sequence>
          <xs:element name="id" type="xs:string"/>
        </xs:sequence>
      </xs:complexType>
      <xs:complexType name="DerivedType">
        <xs:complexContent>
          <xs:extension base="tns:BaseType">
            <xs:group ref="tns:MyGroup"/>
            <xs:attribute name="version" type="xs:string"/>
          </xs:extension>
        </xs:complexContent>
      </xs:complexType>
    </xs:schema>
  )");

  // DerivedType should have a content model with the group ref
  const complex_type* derived = nullptr;
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "DerivedType") {
      derived = &ct;
      break;
    }
  }
  REQUIRE(derived != nullptr);
  CHECK(derived->content().kind == content_kind::element_only);

  auto* cc = std::get_if<complex_content>(&derived->content().detail);
  REQUIRE(cc != nullptr);
  CHECK(cc->derivation == derivation_method::extension);
  CHECK(cc->base_type_name == qname("urn:test", "BaseType"));

  // The content model should exist (from the group ref)
  REQUIRE(cc->content_model.has_value());
  // The group ref should produce particles
  CHECK(!cc->content_model->particles().empty());
}

// ---------------------------------------------------------------------------
// Issue 13: form, elementFormDefault and attributeFormDefault.
//
// Laws (XSD 1.1, section 3.3.2 and section 3.2.2):
//   L1. A local declaration is in the target namespace when its form
//       attribute is "qualified", or when it has no form attribute and the
//       matching schema default is "qualified".  Otherwise it has no
//       namespace.  The schema default is "unqualified" when absent.
//   L2. A form attribute always overrides the schema default.
//   L3. A global element is always in the target namespace.
// ---------------------------------------------------------------------------

namespace {

  const std::string form_tns = "urn:form";

  // Build a schema with one global element "root" (anonymous type with one
  // local element "child" and one local attribute "attr") and one global
  // element "top" of type "xs:string".
  std::string
  form_schema(const std::string& schema_attrs, const std::string& elem_attrs,
              const std::string& attr_attrs) {
    return R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
        targetNamespace="urn:form" )" +
           schema_attrs + R"(>
      <xs:element name="root">
        <xs:complexType>
          <xs:sequence>
            <xs:element name="child" type="xs:string" )" +
           elem_attrs + R"(/>
          </xs:sequence>
          <xs:attribute name="attr" type="xs:string" )" +
           attr_attrs + R"(/>
        </xs:complexType>
      </xs:element>
      <xs:element name="top" type="xs:string"/>
    </xs:schema>)";
  }

  const complex_type&
  root_anon_type(const schema& s) {
    REQUIRE(s.elements().front().definition().complex());
    return *s.elements().front().definition().complex();
  }

  qname
  local_element_name(const schema& s) {
    const auto& cc =
        std::get<complex_content>(root_anon_type(s).content().detail);
    REQUIRE(cc.content_model.has_value());
    REQUIRE(cc.content_model->particles().size() == 1);
    const auto& term = cc.content_model->particles()[0].term;
    const auto* ed = std::get_if<element_decl>(&term);
    REQUIRE(ed != nullptr);
    return ed->name();
  }

  qname
  local_attribute_name(const schema& s) {
    const auto& attrs = root_anon_type(s).attributes();
    REQUIRE(attrs.size() == 1);
    return attrs[0].name;
  }

  struct form_case {
    std::string schema_attrs;
    std::string elem_attrs;
    std::string attr_attrs;
    std::string expected_element_ns;
    std::string expected_attribute_ns;
  };

} // namespace

TEST_CASE("schema_parser: local declaration namespace follows form and "
          "form defaults",
          "[schema_parser][form]") {
  const std::string q = "qualified";
  const std::string u = "unqualified";
  const auto ef = [](const std::string& v) {
    return "elementFormDefault=\"" + v + "\"";
  };
  const auto af = [](const std::string& v) {
    return "attributeFormDefault=\"" + v + "\"";
  };
  const auto form = [](const std::string& v) { return "form=\"" + v + "\""; };

  const std::vector<form_case> cases = {
      // Defaults absent: both unqualified.
      {"", "", "", "", ""},
      // Schema defaults qualified.
      {ef(q), "", "", form_tns, ""},
      {af(q), "", "", "", form_tns},
      {ef(q) + " " + af(q), "", "", form_tns, form_tns},
      // Schema defaults explicitly unqualified.
      {ef(u) + " " + af(u), "", "", "", ""},
      // The form attribute overrides the schema default.
      {ef(u), form(q), "", form_tns, ""},
      {ef(q), form(u), "", "", ""},
      {af(u), "", form(q), "", form_tns},
      {af(q), "", form(u), "", ""},
      // The form attribute works without a schema default.
      {"", form(q), form(q), form_tns, form_tns},
      {"", form(u), form(u), "", ""},
      // The two defaults do not affect each other.
      {ef(q), "", form(u), form_tns, ""},
      {af(q), form(q), "", form_tns, form_tns},
  };

  for (const auto& c : cases) {
    CAPTURE(c.schema_attrs, c.elem_attrs, c.attr_attrs);
    auto s = parse_xsd(form_schema(c.schema_attrs, c.elem_attrs, c.attr_attrs));
    CHECK(local_element_name(s) == qname(c.expected_element_ns, "child"));
    CHECK(local_attribute_name(s) == qname(c.expected_attribute_ns, "attr"));
  }
}

TEST_CASE("schema_parser: global elements keep the target namespace",
          "[schema_parser][form]") {
  for (const std::string defaults : {"", "elementFormDefault=\"qualified\"",
                                     "elementFormDefault=\"unqualified\""}) {
    CAPTURE(defaults);
    auto s = parse_xsd(form_schema(defaults, "", ""));
    REQUIRE(s.elements().size() == 2);
    CHECK(s.elements()[0].name() == qname(form_tns, "root"));
    CHECK(s.elements()[1].name() == qname(form_tns, "top"));
  }
}

TEST_CASE("schema_parser: nested anonymous types use the schema defaults",
          "[schema_parser][form]") {
  auto s = indexed_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:form"
               elementFormDefault="qualified">
      <xs:complexType name="Outer">
        <xs:sequence>
          <xs:element name="mid">
            <xs:complexType>
              <xs:sequence>
                <xs:element name="inner" type="xs:string"
                            form="unqualified"/>
              </xs:sequence>
            </xs:complexType>
          </xs:element>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  std::vector<qname> names;
  for (const auto& ct : s.complex_types()) {
    const auto* cc = std::get_if<complex_content>(&ct.content().detail);
    if (cc == nullptr || !cc->content_model.has_value()) continue;
    for (const auto& p : cc->content_model->particles()) {
      const auto* ed = std::get_if<element_decl>(&p.term);
      if (ed != nullptr) names.push_back(ed->name());
    }
  }
  CHECK_THAT(names, Catch::Matchers::UnorderedEquals(std::vector<qname>{
                        qname("urn:form", "mid"), qname("", "inner")}));
}

TEST_CASE("schema_parser: embedded schema element reads form defaults",
          "[schema_parser][form]") {
  // parse_at_element is the entry point for WSDL embedded schemas.
  std::string xml = form_schema("elementFormDefault=\"qualified\"", "", "");
  expat_reader reader(xml);
  REQUIRE(reader.read());
  schema_parser parser;
  auto s = parser.parse_at_element(reader);
  CHECK(local_element_name(s) == qname(form_tns, "child"));
}

// ---------------------------------------------------------------------------
// Issue 13: every parse path for local declarations applies the scope.
//
// Law (L4): a local declaration has the same namespace on every parse path.
// The paths are: alternative inline type, complexContent, simpleContent,
// named group and named attribute group.
// ---------------------------------------------------------------------------

namespace {

  void
  collect_elements(const model_group& mg, std::vector<qname>& out) {
    for (const auto& p : mg.particles()) {
      const auto* ed = std::get_if<element_decl>(&p.term);
      if (ed != nullptr) out.push_back(ed->name());
    }
  }

  // Names of the local elements in all complex types and named groups.
  std::vector<qname>
  all_local_elements(const schema& s) {
    std::vector<qname> out;
    for (const auto& ct : s.complex_types()) {
      const auto* cc = std::get_if<complex_content>(&ct.content().detail);
      if (cc != nullptr && cc->content_model.has_value())
        collect_elements(*cc->content_model, out);
    }
    for (const auto& g : s.model_group_defs())
      collect_elements(g.group(), out);
    return out;
  }

  // Names of the local attributes in all complex types and attribute groups.
  std::vector<qname>
  all_local_attributes(const schema& s) {
    std::vector<qname> out;
    for (const auto& ct : s.complex_types())
      for (const auto& a : ct.attributes())
        out.push_back(a.name);
    for (const auto& g : s.attribute_group_defs())
      for (const auto& a : g.attributes())
        out.push_back(a.name);
    return out;
  }

  std::string
  qualified_defaults_schema(const std::string& body) {
    return R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
        targetNamespace="urn:form" elementFormDefault="qualified"
        attributeFormDefault="qualified">)" +
           body + "</xs:schema>";
  }

} // namespace

TEST_CASE("schema_parser: form applies inside complexContent extension",
          "[schema_parser][form]") {
  auto s = parse_xsd(qualified_defaults_schema(R"(
    <xs:complexType name="Base"/>
    <xs:complexType name="Derived">
      <xs:complexContent>
        <xs:extension base="tns:Base" xmlns:tns="urn:form">
          <xs:sequence>
            <xs:element name="e_def" type="xs:string"/>
            <xs:element name="e_off" type="xs:string" form="unqualified"/>
          </xs:sequence>
          <xs:attribute name="a_def" type="xs:string"/>
          <xs:attribute name="a_off" type="xs:string" form="unqualified"/>
        </xs:extension>
      </xs:complexContent>
    </xs:complexType>
  )"));
  CHECK_THAT(all_local_elements(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "e_def"), qname("", "e_off")}));
  CHECK_THAT(all_local_attributes(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "a_def"), qname("", "a_off")}));
}

TEST_CASE("schema_parser: form applies inside complexContent restriction",
          "[schema_parser][form]") {
  auto s = parse_xsd(qualified_defaults_schema(R"(
    <xs:complexType name="Base"/>
    <xs:complexType name="Derived">
      <xs:complexContent>
        <xs:restriction base="tns:Base" xmlns:tns="urn:form">
          <xs:sequence>
            <xs:element name="e_def" type="xs:string"/>
          </xs:sequence>
          <xs:attribute name="a_def" type="xs:string"/>
          <xs:attribute name="a_off" type="xs:string" form="unqualified"/>
        </xs:restriction>
      </xs:complexContent>
    </xs:complexType>
  )"));
  CHECK_THAT(all_local_elements(s),
             Catch::Matchers::UnorderedEquals(
                 std::vector<qname>{qname(form_tns, "e_def")}));
  CHECK_THAT(all_local_attributes(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "a_def"), qname("", "a_off")}));
}

TEST_CASE("schema_parser: form applies inside simpleContent",
          "[schema_parser][form]") {
  auto s = parse_xsd(qualified_defaults_schema(R"(
    <xs:complexType name="Ext">
      <xs:simpleContent>
        <xs:extension base="xs:string">
          <xs:attribute name="ext_def" type="xs:string"/>
          <xs:attribute name="ext_off" type="xs:string" form="unqualified"/>
        </xs:extension>
      </xs:simpleContent>
    </xs:complexType>
    <xs:complexType name="Res">
      <xs:simpleContent>
        <xs:restriction base="tns:Ext" xmlns:tns="urn:form">
          <xs:attribute name="res_def" type="xs:string"/>
          <xs:attribute name="res_off" type="xs:string" form="unqualified"/>
        </xs:restriction>
      </xs:simpleContent>
    </xs:complexType>
  )"));
  CHECK_THAT(all_local_attributes(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "ext_def"), qname("", "ext_off"),
                 qname(form_tns, "res_def"), qname("", "res_off")}));
}

TEST_CASE("schema_parser: form applies inside a named attributeGroup",
          "[schema_parser][form]") {
  auto s = parse_xsd(qualified_defaults_schema(R"(
    <xs:attributeGroup name="AG">
      <xs:attribute name="g_def" type="xs:string"/>
      <xs:attribute name="g_off" type="xs:string" form="unqualified"/>
    </xs:attributeGroup>
  )"));
  CHECK_THAT(all_local_attributes(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "g_def"), qname("", "g_off")}));
}

TEST_CASE("schema_parser: form applies inside a named group",
          "[schema_parser][form]") {
  auto s = parse_xsd(qualified_defaults_schema(R"(
    <xs:group name="G">
      <xs:sequence>
        <xs:element name="g_def" type="xs:string"/>
        <xs:element name="g_off" type="xs:string" form="unqualified"/>
      </xs:sequence>
    </xs:group>
  )"));
  CHECK_THAT(all_local_elements(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "g_def"), qname("", "g_off")}));
}

TEST_CASE("schema_parser: form applies inside an alternative inline type",
          "[schema_parser][form]") {
  auto s = indexed_xsd(qualified_defaults_schema(R"(
    <xs:element name="root" type="xs:anyType">
      <xs:alternative test="@k = 'a'">
        <xs:complexType>
          <xs:sequence>
            <xs:element name="alt_def" type="xs:string"/>
            <xs:element name="alt_off" type="xs:string" form="unqualified"/>
          </xs:sequence>
          <xs:attribute name="alt_attr" type="xs:string"/>
        </xs:complexType>
      </xs:alternative>
    </xs:element>
  )"));
  CHECK_THAT(all_local_elements(s),
             Catch::Matchers::UnorderedEquals(std::vector<qname>{
                 qname(form_tns, "alt_def"), qname("", "alt_off")}));
  CHECK_THAT(all_local_attributes(s),
             Catch::Matchers::UnorderedEquals(
                 std::vector<qname>{qname(form_tns, "alt_attr")}));
}

// An annotation can be the first child of a compositor.  It is not a
// particle.
TEST_CASE("schema_parser: annotation in a compositor is not a particle",
          "[schema_parser][annotation]") {
  auto s = indexed_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:test" xmlns:tns="urn:test">
      <xs:complexType name="T">
        <xs:sequence>
          <xs:annotation><xs:documentation>text</xs:documentation></xs:annotation>
          <xs:element name="a" type="xs:string"/>
          <xs:choice>
            <xs:annotation/>
            <xs:element name="b" type="xs:string"/>
            <xs:element name="c" type="xs:string"/>
          </xs:choice>
        </xs:sequence>
      </xs:complexType>
    </xs:schema>
  )");
  REQUIRE(s.complex_types().size() == 1);
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  REQUIRE(cc.content_model->particles().size() == 2);
  const auto* inner = std::get_if<std::unique_ptr<model_group>>(
      &cc.content_model->particles()[1].term);
  REQUIRE(inner != nullptr);
  CHECK((*inner)->particles().size() == 2);
}

// ---------------------------------------------------------------------------
// Track P: conformance of the declaration parser.
//
// Laws:
//   - A declaration keeps every attribute of its start tag, whatever its
//     children are.
//   - Each inline definition has its own identity in the component index.
//   - An xs:boolean attribute is true for "true" and "1", false for "false"
//     and "0", with the whitespace around the value removed.
// ---------------------------------------------------------------------------

namespace {

  std::string
  xsd_text(const std::string& body, const std::string& attributes = "") {
    return "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\" " +
           attributes + ">" + body + "</xs:schema>";
  }

  const complex_type*
  find_complex(const schema& s, const qname& name) {
    for (const auto& ct : s.complex_types()) {
      if (ct.name() == name) return &ct;
    }
    return nullptr;
  }

  const simple_type*
  find_simple(const schema& s, const qname& name) {
    for (const auto& st : s.simple_types()) {
      if (st.name() == name) return &st;
    }
    return nullptr;
  }

  // The number of types (simple and complex) that have the name.
  std::size_t
  count_types(const schema& s, const qname& name) {
    std::size_t count = 0;
    for (const auto& ct : s.complex_types()) {
      if (ct.name() == name) ++count;
    }
    for (const auto& st : s.simple_types()) {
      if (st.name() == name) ++count;
    }
    return count;
  }

  // True when no two types of the schema (simple and complex) have one name.
  bool
  type_names_are_unique(const schema& s) {
    for (const auto& ct : s.complex_types()) {
      if (count_types(s, ct.name()) != 1) return false;
    }
    for (const auto& st : s.simple_types()) {
      if (count_types(s, st.name()) != 1) return false;
    }
    return true;
  }

  void
  collect_declarations(const model_group& mg,
                       std::vector<const element_decl*>& out) {
    for (const auto& p : mg.particles()) {
      if (const auto* ed = std::get_if<element_decl>(&p.term)) {
        out.push_back(ed);
      } else if (const auto* inner =
                     std::get_if<std::unique_ptr<model_group>>(&p.term)) {
        collect_declarations(**inner, out);
      }
    }
  }

  // The local element declarations of all complex types.
  std::vector<const element_decl*>
  local_declarations(const schema& s) {
    std::vector<const element_decl*> out;
    for (const auto& ct : s.complex_types()) {
      const auto* cc = std::get_if<complex_content>(&ct.content().detail);
      if (cc != nullptr && cc->content_model.has_value()) {
        collect_declarations(*cc->content_model, out);
      }
    }
    return out;
  }

  const element_decl*
  local_declaration(const schema& s, const std::string& local_name) {
    for (const auto* ed : local_declarations(s)) {
      if (ed->name().local_name() == local_name) return ed;
    }
    return nullptr;
  }

  const element_decl*
  global_declaration(const schema& s, const std::string& local_name) {
    for (const auto& ed : s.elements()) {
      if (ed.name().local_name() == local_name) return &ed;
    }
    return nullptr;
  }

  // The element `a` in a complex type, declared in four ways: with a type
  // attribute, with an annotation child, with an anonymous complex type and
  // with an anonymous simple type.
  std::vector<std::string>
  local_element_shapes(const std::string& attributes) {
    return {"<xs:element name=\"a\" type=\"xs:int\" " + attributes + "/>",
            "<xs:element name=\"a\" type=\"xs:int\" " + attributes +
                "><xs:annotation/></xs:element>",
            "<xs:element name=\"a\" " + attributes +
                "><xs:complexType/></xs:element>",
            "<xs:element name=\"a\" " + attributes +
                "><xs:simpleType><xs:restriction base=\"xs:int\"/>"
                "</xs:simpleType></xs:element>"};
  }

  schema
  parse_local_element(const std::string& element) {
    return indexed_xsd(xsd_text("<xs:complexType name=\"T\"><xs:sequence>" +
                                element + "</xs:sequence></xs:complexType>"));
  }

} // namespace

TEST_CASE("schema_parser: a local element keeps nillable and abstract",
          "[schema_parser][conformance]") {
  for (const auto& shape :
       local_element_shapes("nillable=\"true\" abstract=\"true\"")) {
    CAPTURE(shape);
    const auto s = parse_local_element(shape);
    const auto* a = local_declaration(s, "a");
    REQUIRE(a != nullptr);
    CHECK(a->nillable());
    CHECK(a->abstract());
  }
}

TEST_CASE("schema_parser: a local element keeps default and fixed",
          "[schema_parser][conformance]") {
  for (const auto& shape : local_element_shapes("default=\"5\" fixed=\"6\"")) {
    CAPTURE(shape);
    const auto s = parse_local_element(shape);
    const auto* a = local_declaration(s, "a");
    REQUIRE(a != nullptr);
    CHECK(a->default_value() == std::optional<std::string>("5"));
    CHECK(a->fixed_value() == std::optional<std::string>("6"));
  }
}

TEST_CASE("schema_parser: a local element has no nillable or abstract by "
          "default",
          "[schema_parser][conformance]") {
  for (const auto& shape : local_element_shapes("")) {
    CAPTURE(shape);
    const auto s = parse_local_element(shape);
    const auto* a = local_declaration(s, "a");
    REQUIRE(a != nullptr);
    CHECK_FALSE(a->nillable());
    CHECK_FALSE(a->abstract());
    CHECK_FALSE(a->default_value().has_value());
  }
}

TEST_CASE("schema_parser: anyAttribute in simpleContent is kept",
          "[schema_parser][conformance]") {
  for (const std::string derivation : {"extension", "restriction"}) {
    CAPTURE(derivation);
    const auto s = indexed_xsd(xsd_text(
        "<xs:complexType name=\"T\"><xs:simpleContent><xs:" + derivation +
        " base=\"xs:string\"><xs:attribute name=\"k\" type=\"xs:string\"/>"
        "<xs:anyAttribute namespace=\"##other\" processContents=\"lax\"/>"
        "</xs:" +
        derivation + "></xs:simpleContent></xs:complexType>"));
    const auto* t = find_complex(s, qname("", "T"));
    REQUIRE(t != nullptr);
    REQUIRE(t->attribute_wildcard().has_value());
    CHECK(t->attribute_wildcard()->ns_constraint ==
          wildcard_ns_constraint::other);
    CHECK(t->attribute_wildcard()->process == process_contents::lax);
    CHECK(t->attributes().size() == 1);
  }
}

TEST_CASE("schema_parser: a local and a global anonymous complex type with "
          "one element name get two names",
          "[schema_parser][conformance][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:element name="r"><xs:complexType><xs:sequence>
      <xs:element name="a"><xs:complexType>
        <xs:attribute name="local" type="xs:string"/>
      </xs:complexType></xs:element>
    </xs:sequence></xs:complexType></xs:element>
    <xs:element name="a"><xs:complexType>
      <xs:attribute name="global" type="xs:string"/>
    </xs:complexType></xs:element>)"));
  CHECK(type_names_are_unique(s));
  const auto* global = global_declaration(s, "a");
  const auto* local = local_declaration(s, "a");
  REQUIRE(global != nullptr);
  REQUIRE(local != nullptr);
  const auto* global_type = find_complex(s, global->type_name());
  const auto* local_type = find_complex(s, local->type_name());
  REQUIRE(global_type != nullptr);
  REQUIRE(local_type != nullptr);
  REQUIRE(global_type->attributes().size() == 1);
  REQUIRE(local_type->attributes().size() == 1);
  CHECK(global_type->attributes()[0].name.local_name() == "global");
  CHECK(local_type->attributes()[0].name.local_name() == "local");
}

TEST_CASE("schema_parser: a local and a global anonymous simple type with "
          "one element name get two names",
          "[schema_parser][conformance][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="T"><xs:sequence>
      <xs:element name="a"><xs:simpleType>
        <xs:restriction base="xs:int"><xs:minInclusive value="1"/>
        </xs:restriction></xs:simpleType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:element name="a"><xs:simpleType>
      <xs:restriction base="xs:int"><xs:maxInclusive value="9"/>
      </xs:restriction></xs:simpleType></xs:element>)"));
  CHECK(type_names_are_unique(s));
  const auto* global_type =
      find_simple(s, global_declaration(s, "a")->type_name());
  const auto* local_type =
      find_simple(s, local_declaration(s, "a")->type_name());
  REQUIRE(global_type != nullptr);
  REQUIRE(local_type != nullptr);
  CHECK(global_type->facets().max_inclusive.has_value());
  CHECK_FALSE(global_type->facets().min_inclusive.has_value());
  CHECK(local_type->facets().min_inclusive.has_value());
  CHECK_FALSE(local_type->facets().max_inclusive.has_value());
}

TEST_CASE("schema_parser: identical local and global definitions have distinct "
          "identities",
          "[schema_parser][conformance][anonymous]") {
  // A local element before the global element has the same name and the
  // same definition. Each declaration owns a separate type.
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="T"><xs:sequence>
      <xs:element name="a"><xs:simpleType>
        <xs:restriction base="xs:int"><xs:minInclusive value="1"/>
        </xs:restriction></xs:simpleType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:element name="a"><xs:simpleType>
      <xs:restriction base="xs:int"><xs:minInclusive value="1"/>
      </xs:restriction></xs:simpleType></xs:element>)"));
  CHECK(type_names_are_unique(s));
  CHECK(s.simple_types().size() == 2);
  CHECK(global_declaration(s, "a")->type_name() !=
        local_declaration(s, "a")->type_name());
}

TEST_CASE("schema_parser: an anonymous simple type and an anonymous complex "
          "type with one element name get two names",
          "[schema_parser][conformance][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="T1"><xs:sequence>
      <xs:element name="a"><xs:simpleType>
        <xs:restriction base="xs:int"/></xs:simpleType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:complexType name="T2"><xs:sequence>
      <xs:element name="a"><xs:complexType>
        <xs:attribute name="k" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>)"));
  CHECK(type_names_are_unique(s));
  const auto decls = local_declarations(s);
  REQUIRE(decls.size() == 2);
  CHECK(decls[0]->type_name() != decls[1]->type_name());
}

TEST_CASE("schema_parser: a named type does not hide an anonymous type "
          "with the name that the anonymous type would get",
          "[schema_parser][conformance][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="a_type">
      <xs:attribute name="named" type="xs:string"/>
    </xs:complexType>
    <xs:element name="a"><xs:complexType>
      <xs:attribute name="anonymous" type="xs:string"/>
    </xs:complexType></xs:element>)"));
  CHECK(type_names_are_unique(s));
  const auto* named = find_complex(s, qname("", "a_type"));
  REQUIRE(named != nullptr);
  CHECK(named->attributes()[0].name.local_name() == "named");
  const auto* anonymous =
      find_complex(s, global_declaration(s, "a")->type_name());
  REQUIRE(anonymous != nullptr);
  CHECK(anonymous->attributes()[0].name.local_name() == "anonymous");
}

TEST_CASE("schema_parser: a named simple type does not hide an anonymous "
          "simple type with the name that the anonymous type would get",
          "[schema_parser][conformance][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:simpleType name="a_type">
      <xs:restriction base="xs:string"><xs:maxLength value="3"/>
      </xs:restriction></xs:simpleType>
    <xs:element name="a"><xs:simpleType>
      <xs:restriction base="xs:string"><xs:minLength value="5"/>
      </xs:restriction></xs:simpleType></xs:element>)"));
  CHECK(type_names_are_unique(s));
  const auto* anonymous =
      find_simple(s, global_declaration(s, "a")->type_name());
  REQUIRE(anonymous != nullptr);
  CHECK(anonymous->facets().min_length == std::optional<std::size_t>(5));
}

TEST_CASE(
    "schema_parser: identical anonymous complex types have distinct identities",
    "[schema_parser][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="P1"><xs:sequence>
      <xs:element name="x"><xs:complexType>
        <xs:attribute name="k" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:complexType name="P2"><xs:sequence>
      <xs:element name="x"><xs:complexType>
        <xs:attribute name="k" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>)"));
  const auto decls = local_declarations(s);
  REQUIRE(decls.size() == 2);
  CHECK(decls[0]->type_name() != decls[1]->type_name());
  CHECK(count_types(s, decls[0]->type_name()) == 1);
  CHECK(s.complex_types().size() == 4);
}

TEST_CASE("schema_parser: three different anonymous complex types get three "
          "names",
          "[schema_parser][anonymous]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:complexType name="P1"><xs:sequence>
      <xs:element name="x"><xs:complexType>
        <xs:attribute name="k1" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:complexType name="P2"><xs:sequence>
      <xs:element name="x"><xs:complexType>
        <xs:attribute name="k2" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>
    <xs:complexType name="P3"><xs:sequence>
      <xs:element name="x"><xs:complexType>
        <xs:attribute name="k3" type="xs:string"/></xs:complexType></xs:element>
    </xs:sequence></xs:complexType>)"));
  const auto decls = local_declarations(s);
  REQUIRE(decls.size() == 3);
  for (const auto* d : decls)
    CHECK(count_types(s, d->type_name()) == 1);
  CHECK(s.complex_types().size() == 6);
  CHECK(type_names_are_unique(s));
}

TEST_CASE("schema_parser: several patterns of one restriction are all kept",
          "[schema_parser][conformance][facet]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:simpleType name="S"><xs:restriction base="xs:string">
      <xs:pattern value="a+"/><xs:pattern value="b+"/>
    </xs:restriction></xs:simpleType>)"));
  REQUIRE(s.simple_types().size() == 1);
  CHECK(s.simple_types()[0].facets().patterns ==
        std::vector<std::string>{"a+", "b+"});
}

TEST_CASE("schema_parser: the whiteSpace facet is kept",
          "[schema_parser][conformance][facet]") {
  const std::vector<std::pair<std::string, whitespace_mode>> cases = {
      {"preserve", whitespace_mode::preserve},
      {"replace", whitespace_mode::replace},
      {"collapse", whitespace_mode::collapse}};
  for (const auto& [text, mode] : cases) {
    CAPTURE(text);
    const auto s = parse_xsd(
        xsd_text("<xs:simpleType name=\"S\"><xs:restriction base=\"xs:string\">"
                 "<xs:whiteSpace value=\"" +
                 text + "\"/></xs:restriction></xs:simpleType>"));
    REQUIRE(s.simple_types().size() == 1);
    CHECK(s.simple_types()[0].facets().whitespace ==
          std::optional<whitespace_mode>(mode));
  }
  const auto none = parse_xsd(
      xsd_text("<xs:simpleType name=\"S\"><xs:restriction base=\"xs:string\"/>"
               "</xs:simpleType>"));
  CHECK_FALSE(none.simple_types()[0].facets().whitespace.has_value());
}

TEST_CASE("schema_parser: the facets round-trip through the schema writer",
          "[schema_parser][conformance][facet]") {
  const auto original = parse_xsd(xsd_text(R"(
    <xs:simpleType name="S"><xs:restriction base="xs:string">
      <xs:whiteSpace value="replace"/>
      <xs:pattern value="a+"/><xs:pattern value="b+"/>
    </xs:restriction></xs:simpleType>)"));
  const auto again = parse_xsd(xsd_write_string(original));
  REQUIRE(again.simple_types().size() == 1);
  CHECK(again.simple_types()[0].facets() ==
        original.simple_types()[0].facets());
  CHECK(again.simple_types()[0].facets().patterns.size() == 2);
  CHECK(again.simple_types()[0].facets().whitespace ==
        std::optional<whitespace_mode>(whitespace_mode::replace));
}

TEST_CASE("schema_parser: the whiteSpace facet in simpleContent is kept",
          "[schema_parser][conformance][facet]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:complexType name="T"><xs:simpleContent>
      <xs:restriction base="xs:string">
        <xs:whiteSpace value="collapse"/><xs:pattern value="a"/>
        <xs:pattern value="b"/>
      </xs:restriction></xs:simpleContent></xs:complexType>)"));
  const auto* t = find_complex(s, qname("", "T"));
  REQUIRE(t != nullptr);
  const auto& sc = std::get<simple_content>(t->content().detail);
  CHECK(sc.facets.whitespace ==
        std::optional<whitespace_mode>(whitespace_mode::collapse));
  CHECK(sc.facets.patterns == std::vector<std::string>{"a", "b"});
}

TEST_CASE("schema_parser: openContent and assert in a derivation are kept",
          "[schema_parser][conformance]") {
  for (const std::string derivation : {"extension", "restriction"}) {
    CAPTURE(derivation);
    const auto s = parse_xsd(xsd_text(
        "<xs:complexType name=\"Base\"/>"
        "<xs:complexType name=\"T\"><xs:complexContent><xs:" +
        derivation +
        " base=\"Base\"><xs:openContent mode=\"suffix\">"
        "<xs:any namespace=\"##other\" processContents=\"lax\"/>"
        "</xs:openContent><xs:sequence/><xs:assert test=\"true()\"/></xs:" +
        derivation + "></xs:complexContent></xs:complexType>"));
    const auto* t = find_complex(s, qname("", "T"));
    REQUIRE(t != nullptr);
    REQUIRE(t->open_content_value().has_value());
    CHECK(t->open_content_value()->mode == open_content_mode::suffix);
    CHECK(t->open_content_value()->wc.process == process_contents::lax);
    REQUIRE(t->assertions().size() == 1);
    CHECK(t->assertions()[0].test == "true()");
  }
}

TEST_CASE("schema_parser: an xs:boolean attribute reads true, 1, false and 0",
          "[schema_parser][conformance][boolean]") {
  const std::vector<std::pair<std::string, bool>> cases = {
      {"true", true},   {"1", true},  {" true ", true},   {"\t1\n", true},
      {"false", false}, {"0", false}, {" false ", false}, {" 0 ", false}};
  for (const auto& [text, expected] : cases) {
    CAPTURE(text, expected);
    const std::string v = "=\"" + text + "\"";

    const auto local = parse_local_element("<xs:element name=\"a\" nillable" +
                                           v + " abstract" + v + "/>");
    REQUIRE(local_declaration(local, "a") != nullptr);
    CHECK(local_declaration(local, "a")->nillable() == expected);
    CHECK(local_declaration(local, "a")->abstract() == expected);

    const auto global = parse_xsd(xsd_text("<xs:element name=\"a\" nillable" +
                                           v + " abstract" + v + "/>"));
    CHECK(global.elements()[0].nillable() == expected);
    CHECK(global.elements()[0].abstract() == expected);

    const auto global_anonymous =
        parse_xsd(xsd_text("<xs:element name=\"a\" nillable" + v + " abstract" +
                           v + "><xs:complexType/></xs:element>"));
    CHECK(global_anonymous.elements()[0].nillable() == expected);
    CHECK(global_anonymous.elements()[0].abstract() == expected);

    const auto named = parse_xsd(xsd_text(
        "<xs:complexType name=\"T\" abstract" + v + " mixed" + v + "/>"));
    CHECK(named.complex_types()[0].abstract() == expected);
    CHECK(named.complex_types()[0].mixed() == expected);

    const auto anonymous =
        parse_xsd(xsd_text("<xs:element name=\"a\"><xs:complexType mixed" + v +
                           "/></xs:element>"));
    CHECK(anonymous.elements()[0].definition().complex()->mixed() == expected);

    const auto in_local = parse_local_element(
        "<xs:element name=\"a\"><xs:complexType mixed" + v + "/></xs:element>");
    CHECK(find_complex(in_local, local_declaration(in_local, "a")->type_name())
              ->mixed() == expected);

    const auto in_content = parse_xsd(xsd_text(
        "<xs:complexType name=\"B\"/><xs:complexType name=\"T\">"
        "<xs:complexContent mixed" +
        v +
        "><xs:extension base=\"B\"/></xs:complexContent></xs:complexType>"));
    CHECK(find_complex(in_content, qname("", "T"))->content().kind ==
          (expected ? content_kind::mixed : content_kind::element_only));
  }
}

TEST_CASE("schema_parser: the occurrence of the top compositor of a complex "
          "type is kept",
          "[schema_parser][conformance][occurrence]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:complexType name="Base"/>
    <xs:complexType name="Plain"><xs:sequence maxOccurs="1000">
      <xs:element name="a"/></xs:sequence></xs:complexType>
    <xs:complexType name="Ext"><xs:complexContent><xs:extension base="Base">
      <xs:choice minOccurs="0" maxOccurs="unbounded">
      <xs:element name="a"/></xs:choice></xs:extension></xs:complexContent>
    </xs:complexType>
    <xs:complexType name="Res"><xs:complexContent><xs:restriction base="Base">
      <xs:all minOccurs="0"><xs:element name="a"/></xs:all>
      </xs:restriction></xs:complexContent></xs:complexType>)"));

  struct expectation {
    std::string type;
    compositor_kind kind;
    std::size_t min_occurs;
    std::size_t max_occurs;
  };

  const std::vector<expectation> expectations = {
      {"Plain", compositor_kind::sequence, 1, 1000},
      {"Ext", compositor_kind::choice, 0, unbounded},
      {"Res", compositor_kind::all, 0, 1}};
  for (const auto& e : expectations) {
    CAPTURE(e.type);
    const auto* t = find_complex(s, qname("", e.type));
    REQUIRE(t != nullptr);
    const auto& cc = std::get<complex_content>(t->content().detail);
    REQUIRE(cc.content_model.has_value());
    REQUIRE(cc.content_model->particles().size() == 1);
    const auto& wrapper = cc.content_model->particles()[0];
    const auto* inner =
        std::get_if<std::unique_ptr<model_group>>(&wrapper.term);
    REQUIRE(inner != nullptr);
    CHECK((*inner)->compositor() == e.kind);
    CHECK(wrapper.occurs.min_occurs == e.min_occurs);
    CHECK(wrapper.occurs.max_occurs == e.max_occurs);
  }
}

TEST_CASE("schema_parser: a compositor with the occurrence 1 is not wrapped",
          "[schema_parser][occurrence]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:complexType name="T"><xs:sequence minOccurs="1" maxOccurs="1">
      <xs:element name="a"/></xs:sequence></xs:complexType>)"));
  const auto& cc =
      std::get<complex_content>(s.complex_types()[0].content().detail);
  REQUIRE(cc.content_model.has_value());
  CHECK(cc.content_model->compositor() == compositor_kind::sequence);
  REQUIRE(cc.content_model->particles().size() == 1);
  CHECK(std::holds_alternative<element_decl>(
      cc.content_model->particles()[0].term));
}

TEST_CASE("schema_parser: a substitution group cycle gives no type and no "
          "endless loop",
          "[schema_parser][substitution]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:element name="a" substitutionGroup="b"/>
    <xs:element name="b" substitutionGroup="a"/>
    <xs:element name="c" substitutionGroup="c"/>)"));
  REQUIRE(s.elements().size() == 3);
  for (const auto& e : s.elements()) {
    CAPTURE(e.name().local_name());
    CHECK(e.type_name() == qname(xs_ns, "anyType"));
  }
}

TEST_CASE("schema_parser: a substitution group head outside the document "
          "gives no type",
          "[schema_parser][substitution]") {
  const auto s = parse_xsd(xsd_text(
      R"(<xs:element name="a" substitutionGroup="o:head" xmlns:o="urn:o"/>)"));
  REQUIRE(s.elements().size() == 1);
  CHECK(s.elements()[0].type_name() == qname(xs_ns, "anyType"));
  CHECK(s.elements()[0].substitution_group() == qname("urn:o", "head"));
}

TEST_CASE("schema_parser: a substitution group chain gives the type of the "
          "last head",
          "[schema_parser][substitution]") {
  const auto s = parse_xsd(xsd_text(R"(
    <xs:element name="a" substitutionGroup="b"/>
    <xs:element name="b" substitutionGroup="c"/>
    <xs:element name="c" type="xs:int"/>)"));
  REQUIRE(s.elements().size() == 3);
  CHECK(s.elements()[0].type_name() == qname(xs_ns, "int"));
  CHECK(s.elements()[1].type_name() == qname(xs_ns, "int"));
}

TEST_CASE("schema_parser: a global attribute is in the target namespace",
          "[schema_parser][attribute]") {
  const auto s = parse_xsd(xsd_text(
      R"(<xs:attribute name="g" type="xs:string"/>)",
      R"(targetNamespace="urn:t" attributeFormDefault="unqualified")"));
  REQUIRE(s.attributes().size() == 1);
  CHECK(s.attributes()[0].name() == qname("urn:t", "g"));
}

TEST_CASE("schema_parser: form and use=prohibited on a local attribute",
          "[schema_parser][attribute][form]") {
  const auto s = parse_xsd(xsd_text(
      R"(<xs:complexType name="T">
           <xs:attribute name="p" type="xs:string" form="qualified"
                         use="prohibited"/>
           <xs:attribute name="q" type="xs:string" form="unqualified"
                         use="prohibited"/>
         </xs:complexType>)",
      R"(targetNamespace="urn:t")"));
  REQUIRE(s.complex_types().size() == 1);
  const auto& attributes = s.complex_types()[0].attributes();
  REQUIRE(attributes.size() == 2);
  CHECK(attributes[0].name == qname("urn:t", "p"));
  CHECK(attributes[0].prohibited);
  CHECK(attributes[1].name == qname("", "q"));
  CHECK(attributes[1].prohibited);
}

// ---------------------------------------------------------------------------
// Track P: review findings.
//
// Laws:
//   - The text of an xs:boolean attribute, without the whitespace around it,
//     is one of "true", "1", "false" and "0".  Any other text is a parse
//     error.
//   - The value of an xs:whiteSpace facet is "preserve", "replace" or
//     "collapse".  Any other value is a parse error.  The schema writer and
//     the schema parser are inverse for the mode of the facet.
//   - A later type name cannot hide an inline definition.
//   - The attribute mixed of xs:complexContent overrides the attribute mixed
//     of xs:complexType.
// ---------------------------------------------------------------------------

TEST_CASE("schema_parser: a ref attribute reads use=prohibited",
          "[schema_parser][attribute]") {
  const auto s = parse_xsd(xsd_text(
      R"(<xs:complexType name="T">
           <xs:attribute ref="x" use="prohibited"/>
           <xs:attribute ref="y"/>
           <xs:attribute ref="z" use="required"/>
         </xs:complexType>)"));
  REQUIRE(s.complex_types().size() == 1);
  const auto& attributes = s.complex_types()[0].attributes();
  REQUIRE(attributes.size() == 3);
  CHECK(attributes[0].is_reference);
  CHECK(attributes[0].prohibited);
  CHECK_FALSE(attributes[0].required);
  CHECK(attributes[1].is_reference);
  CHECK_FALSE(attributes[1].prohibited);
  CHECK_FALSE(attributes[1].required);
  CHECK(attributes[2].required);
  CHECK_FALSE(attributes[2].prohibited);
}

TEST_CASE("schema_parser: an xs:pattern without a value is an error",
          "[schema_parser][facet]") {
  CHECK_THROWS_AS(
      parse_xsd(xsd_text(
          R"(<xs:simpleType name="S"><xs:restriction base="xs:string">
               <xs:pattern/></xs:restriction></xs:simpleType>)")),
      std::runtime_error);
}

TEST_CASE("schema_parser: an unknown or missing whiteSpace value is an error",
          "[schema_parser][facet]") {
  for (const std::string attribute : {" value=\"bogus\"", ""}) {
    CAPTURE(attribute);
    CHECK_THROWS_AS(
        parse_xsd(xsd_text(
            "<xs:simpleType name=\"S\"><xs:restriction base=\"xs:string\">"
            "<xs:whiteSpace" +
            attribute + "/></xs:restriction></xs:simpleType>")),
        std::runtime_error);
  }
}

TEST_CASE("schema_parser: an invalid xs:boolean text is an error",
          "[schema_parser][conformance][boolean]") {
  for (const std::string text : {"yes", "no", "TRUE", "2", "", " "}) {
    CAPTURE(text);
    const std::string v = "=\"" + text + "\"";
    CHECK_THROWS_AS(
        parse_xsd(xsd_text("<xs:element name=\"a\" nillable" + v + "/>")),
        std::runtime_error);
    CHECK_THROWS_AS(
        parse_xsd(xsd_text("<xs:complexType name=\"T\" mixed" + v + "/>")),
        std::runtime_error);
  }
}

namespace {

  // The reference for the law of the xs:boolean text.  The result is empty
  // for a text that is not a boolean.
  std::optional<bool>
  reference_boolean(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\n\r");
    const auto last = text.find_last_not_of(" \t\n\r");
    const std::string value = first == std::string::npos
                                  ? std::string()
                                  : text.substr(first, last - first + 1);
    if (value == "true" || value == "1") {
      return true;
    } else if (value == "false" || value == "0") {
      return false;
    } else {
      return std::nullopt;
    }
  }

  // True when the parser reads `nillable` with the text as the value of the
  // global element a, and the result is the same as the reference.
  bool
  nillable_agrees_with_reference(const std::string& text) {
    const std::string xml =
        xsd_text("<xs:element name=\"a\" nillable=\"" + text + "\"/>");
    const auto expected = reference_boolean(text);
    if (expected.has_value()) {
      return parse_xsd(xml).elements()[0].nillable() == *expected;
    } else {
      try {
        parse_xsd(xml);
        return false;
      } catch (const std::runtime_error&) { return true; }
    }
  }

} // namespace

TEST_CASE("schema_parser: the xs:boolean text agrees with the reference",
          "[schema_parser][conformance][boolean][property]") {
  CHECK(rc::check("a text of the alphabet of the boolean cases", [] {
    const auto text = *rc::gen::container<std::string>(
        rc::gen::element('t', 'r', 'u', 'e', 'f', 'a', 'l', 's', '0', '1', '2',
                         ' ', '\t', 'n', 'o'));
    RC_ASSERT(nillable_agrees_with_reference(text));
  }));
  CHECK(rc::check("a valid text with whitespace around it", [] {
    const auto word = *rc::gen::element<std::string>("true", "1", "false", "0");
    const auto before =
        *rc::gen::container<std::string>(rc::gen::element(' ', '\t', '\n'));
    const auto after =
        *rc::gen::container<std::string>(rc::gen::element(' ', '\t', '\n'));
    RC_ASSERT(nillable_agrees_with_reference(before + word + after));
  }));
}

TEST_CASE("schema_parser: the facets round-trip for every whiteSpace mode",
          "[schema_parser][conformance][facet][property]") {
  CHECK(rc::check("write then parse keeps the mode", [] {
    const auto mode =
        *rc::gen::element(whitespace_mode::preserve, whitespace_mode::replace,
                          whitespace_mode::collapse);
    const std::string text = mode == whitespace_mode::preserve  ? "preserve"
                             : mode == whitespace_mode::replace ? "replace"
                                                                : "collapse";
    const auto original = parse_xsd(
        xsd_text("<xs:simpleType name=\"S\"><xs:restriction base=\"xs:string\">"
                 "<xs:whiteSpace value=\"" +
                 text + "\"/></xs:restriction></xs:simpleType>"));
    const auto written = xsd_write_string(original);
    RC_ASSERT(written.find("value=\"" + text + "\"") != std::string::npos);
    const auto again = parse_xsd(written);
    RC_ASSERT(again.simple_types()[0].facets().whitespace ==
              std::optional<whitespace_mode>(mode));
  }));
}

TEST_CASE("a later named simple type remains distinct from the inline type",
          "[schema_parser][conformance][names]") {
  auto s = parse_xsd(xsd_text(R"(
    <xs:element name="a"><xs:simpleType><xs:restriction base="xs:int"/>
    </xs:simpleType></xs:element>
    <xs:simpleType name="a_type"><xs:restriction base="xs:int"/>
    </xs:simpleType>)"));
  REQUIRE(s.simple_types().size() == 1);
  CHECK(s.simple_types()[0].name() == qname("", "a_type"));
  REQUIRE(s.elements()[0].definition().simple());
  CHECK(s.elements()[0].definition().simple()->name() == qname{});
}

TEST_CASE("schema_parser: an inline attribute type does not take the name of "
          "an anonymous complex type",
          "[schema_parser][conformance][names]") {
  const std::string element_a =
      R"(<xs:element name="a"><xs:complexType><xs:sequence/></xs:complexType>
         </xs:element>)";
  const std::string inline_attribute =
      R"(<xs:attribute name="a"><xs:simpleType><xs:restriction base="xs:int"/>
         </xs:simpleType></xs:attribute>)";

  SECTION("local attribute") {
    const auto s = indexed_xsd(
        xsd_text(element_a + "<xs:element name=\"r\"><xs:complexType>" +
                 inline_attribute + "</xs:complexType></xs:element>"));
    CHECK(type_names_are_unique(s));
    const auto* r = find_complex(s, s.elements()[1].type_name());
    REQUIRE(r != nullptr);
    REQUIRE(r->attributes().size() == 1);
    CHECK(find_simple(s, r->attributes()[0].type_name) != nullptr);
  }
  SECTION("global attribute") {
    const auto s = indexed_xsd(xsd_text(element_a + inline_attribute));
    CHECK(type_names_are_unique(s));
    REQUIRE(s.attributes().size() == 1);
    CHECK(find_simple(s, s.attributes()[0].type_name()) != nullptr);
  }
}

TEST_CASE("schema_parser: mixed in complexContent overrides mixed in "
          "complexType",
          "[schema_parser][conformance][boolean]") {
  const std::vector<std::tuple<std::string, std::string, content_kind>> cases =
      {{"true", "false", content_kind::element_only},
       {"false", "true", content_kind::mixed},
       {"true", "", content_kind::mixed},
       {"", "", content_kind::element_only}};
  for (const auto& [on_type, on_content, expected] : cases) {
    CAPTURE(on_type, on_content);
    const auto attribute = [](const std::string& value) {
      return value.empty() ? std::string() : " mixed=\"" + value + "\"";
    };
    const auto s = indexed_xsd(xsd_text(
        "<xs:complexType name=\"B\"/><xs:complexType name=\"T\"" +
        attribute(on_type) + "><xs:complexContent" + attribute(on_content) +
        "><xs:extension base=\"B\"><xs:sequence/></xs:extension>"
        "</xs:complexContent></xs:complexType>"));
    const auto* t = find_complex(s, qname("", "T"));
    REQUIRE(t != nullptr);
    CHECK(t->content().kind == expected);
    CHECK(t->mixed() == (expected == content_kind::mixed));
  }
}

TEST_CASE("schema_parser: an alternative with an inline type in an element "
          "without a type",
          "[schema_parser][conformance][alternative]") {
  const auto s = indexed_xsd(xsd_text(R"(
    <xs:element name="e">
      <xs:alternative test="@k = 'n'"><xs:simpleType>
        <xs:restriction base="xs:int"/></xs:simpleType></xs:alternative>
      <xs:alternative test="@k = 'c'"><xs:complexType><xs:sequence/>
        </xs:complexType></xs:alternative>
      <xs:alternative type="xs:string"/>
    </xs:element>)"));
  REQUIRE(s.elements().size() == 1);
  CHECK(s.elements()[0].type_name() == qname(xs_ns, "anyType"));
  const auto& alternatives = s.elements()[0].type_alternatives();
  REQUIRE(alternatives.size() == 3);
  CHECK(alternatives[0].test == std::optional<std::string>("@k = 'n'"));
  CHECK(find_simple(s, alternatives[0].type_name) != nullptr);
  CHECK(find_complex(s, alternatives[1].type_name) != nullptr);
  CHECK(alternatives[0].type_name != alternatives[1].type_name);
  CHECK(alternatives[2].type_name == qname(xs_ns, "string"));
  CHECK(type_names_are_unique(s));
}

TEST_CASE("schema_parser: an assert in simpleContent is kept",
          "[schema_parser][conformance]") {
  for (const std::string derivation : {"extension", "restriction"}) {
    CAPTURE(derivation);
    const auto s = indexed_xsd(xsd_text(
        "<xs:complexType name=\"T\"><xs:simpleContent><xs:" + derivation +
        " base=\"xs:int\"><xs:attribute name=\"k\" type=\"xs:int\"/>"
        "<xs:assert test=\"@k = 1\"/></xs:" +
        derivation + "></xs:simpleContent></xs:complexType>"));
    const auto* t = find_complex(s, qname("", "T"));
    REQUIRE(t != nullptr);
    REQUIRE(t->assertions().size() == 1);
    CHECK(t->assertions()[0].test == "@k = 1");
    CHECK(t->attributes().size() == 1);
  }
}

TEST_CASE("schema_parser: wildcard exclusions use the local namespace scope",
          "[schema_parser]") {
  const auto s = indexed_xsd(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="urn:t" xmlns:p="urn:outer">
      <xs:complexType name="Open">
        <xs:sequence><xs:any notNamespace="##targetNamespace ##local"
           xmlns:p="urn:inner" notQName="p:x p:y"/></xs:sequence>
        <xs:anyAttribute notNamespace="urn:other" notQName="p:z"/>
      </xs:complexType>
    </xs:schema>)");
  const auto& type = s.complex_types().at(0);
  const auto& group = std::get<complex_content>(type.content().detail);
  const auto& w =
      std::get<wildcard>(group.content_model->particles().at(0).term);
  CHECK(w.except_namespaces == std::vector<std::string>{"urn:t", ""});
  CHECK(w.except_names ==
        std::vector<qname>{{"urn:inner", "x"}, {"urn:inner", "y"}});
  REQUIRE(type.attribute_wildcard());
  CHECK(type.attribute_wildcard()->except_names ==
        std::vector<qname>{{"urn:outer", "z"}});
  CHECK(type.attribute_wildcard()->except_namespaces ==
        std::vector<std::string>{"urn:other"});
}

TEST_CASE("schema_parser: invalid or unsupported exclusions are diagnosed",
          "[schema_parser]") {
  for (const auto* attrs :
       {R"(namespace="##any" notNamespace="urn:x")", R"(notQName="##defined")",
        R"(notQName="##definedSibling")", R"(notQName="unbound:a")",
        R"(notNamespace="##any")"}) {
    const std::string head =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"><xs:complexType name="T"><xs:sequence><xs:any )";
    CHECK_THROWS(indexed_xsd(head + attrs +
                             "/></xs:sequence></xs:complexType></xs:schema>"));
  }
}

TEST_CASE("inline definitions belong to the declaration",
          "[schema_parser][inline]") {
  expat_reader reader(R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
    <xs:element name="a"><xs:complexType><xs:attribute name="n"><xs:simpleType>
      <xs:restriction base="xs:int"/></xs:simpleType></xs:attribute></xs:complexType></xs:element>
    <xs:complexType name="a_type"/></xs:schema>)");
  auto s = schema_parser().parse(reader);
  REQUIRE(s.complex_types().size() == 1);
  CHECK(s.simple_types().empty());
  const auto& a = s.elements().front();
  CHECK(a.type_name() == qname{});
  REQUIRE(a.definition().complex());
  const auto& attr = a.definition().complex()->attributes().front();
  REQUIRE(attr.definition.simple());
  CHECK(attr.definition.simple()->name() == qname{});
  auto xml = xsd_write_string(s);
  auto roundtrip = parse_xsd(xml);
  CHECK(roundtrip.elements().front() == a);
}

TEST_CASE("moving indexed documents preserves inline union members",
          "[schema_parser][inline]") {
  auto document = parse_xsd(xsd_text(R"(
    <xs:simpleType name="values">
      <xs:union memberTypes="xs:int">
        <xs:simpleType><xs:list><xs:simpleType>
          <xs:restriction base="xs:boolean"/>
        </xs:simpleType></xs:list></xs:simpleType>
      </xs:union>
    </xs:simpleType>)"));
  const auto original = xsd_write_string(document);
  schema_set source;
  source.add(std::move(document));
  source.resolve();
  auto documents = source.take_schemas();
  schema_set destination;
  destination.add(parse_xsd(xsd_text(R"(
    <xs:element name="first"><xs:simpleType>
      <xs:restriction base="xs:date"/>
    </xs:simpleType></xs:element>)")));
  destination.add(std::move(documents.front()));
  destination.resolve();
  const auto& moved = destination.schemas().back();
  REQUIRE(moved.simple_types().size() == 3);
  const auto& members = moved.simple_types().front().member_type_names();
  REQUIRE(members.size() == 2);
  const auto* list = destination.find_simple_type(members.back());
  REQUIRE(list);
  REQUIRE(list->variety() == simple_type_variety::list);
  REQUIRE(list->item_type_name());
  const auto* item = destination.find_simple_type(*list->item_type_name());
  REQUIRE(item);
  CHECK(item->base_type_name() == qname{xs_ns, "boolean"});
  CHECK(xsd_write_string(moved) == original);
}
