#include <xb/codegen.hpp>
#include <xb/cpp_code.hpp>
#include <xb/cpp_writer.hpp>
#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/validation/grammar.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_exception.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace xb;

static const std::string xs_ns = "http://www.w3.org/2001/XMLSchema";

static schema_set
make_schema_set(schema s) {
  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();
  return ss;
}

static type_map
default_types() {
  return type_map::defaults();
}

// Helper to find a struct declaration in a cpp_file
static const cpp_struct*
find_struct(const cpp_file& file, const std::string& name) {
  for (const auto& ns : file.namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* s = std::get_if<cpp_struct>(&decl)) {
        if (s->name == name) return s;
      }
    }
  }
  return nullptr;
}

// Helper to find an enum declaration in a cpp_file
static const cpp_enum*
find_enum(const cpp_file& file, const std::string& name) {
  for (const auto& ns : file.namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* e = std::get_if<cpp_enum>(&decl)) {
        if (e->name == name) return e;
      }
    }
  }
  return nullptr;
}

// Helper to find a type alias declaration
static const cpp_type_alias*
find_alias(const cpp_file& file, const std::string& name) {
  for (const auto& ns : file.namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* a = std::get_if<cpp_type_alias>(&decl)) {
        if (a->name == name) return a;
      }
    }
  }
  return nullptr;
}

// Helper to find a function declaration
static const cpp_function*
find_function(const cpp_file& file, const std::string& name) {
  for (const auto& ns : file.namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* f = std::get_if<cpp_function>(&decl)) {
        if (f->name == name) return f;
      }
    }
  }
  return nullptr;
}

// Helper to find a field in a struct
static const cpp_field*
find_field(const cpp_struct& s, const std::string& name) {
  for (const auto& f : s.fields) {
    if (f.name == name) return &f;
  }
  return nullptr;
}

// TDD step 1: Empty schema -> empty cpp_file
TEST_CASE("empty schema produces empty file", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");
  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  CHECK(files[0].namespaces.size() == 1);
  CHECK(files[0].namespaces[0].declarations.empty());
}

// TDD step 2: Schema with target namespace -> file wrapped in C++ namespace
TEST_CASE("target namespace maps to C++ namespace", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/order");
  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.namespace_map["http://example.com/order"] = "example::order";
  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  REQUIRE(files[0].namespaces.size() == 1);
  CHECK(files[0].namespaces[0].name == "example::order");
}

TEST_CASE("default namespace uses short name from URI", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/order");
  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  // No explicit namespace_map — should derive "order" from last URI segment
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  REQUIRE(files[0].namespaces.size() == 1);
  CHECK(files[0].namespaces[0].name == "order");
}

TEST_CASE("full_uri namespace style restores old mangled names", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/order");
  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.ns_style = namespace_style::full_uri;
  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  REQUIRE(files[0].namespaces.size() == 1);
  CHECK(files[0].namespaces[0].name == "example::com::order");
}

TEST_CASE("default namespace cross-reference uses short name", "[codegen]") {
  // Schema with a type that references a type from another namespace
  auto xs_ns = "http://www.w3.org/2001/XMLSchema";
  auto ns_order = "http://example.com/order";
  auto ns_types = "http://example.com/types";

  std::vector<particle> p1;
  p1.emplace_back(
      element_decl(qname{ns_order, "item"}, qname{ns_types, "ItemType"}));
  auto seq1 = model_group(compositor_kind::sequence, std::move(p1));
  content_type ct1(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq1)));

  schema s1;
  s1.set_target_namespace(ns_order);
  s1.add_complex_type(
      complex_type(qname{ns_order, "OrderType"}, false, false, std::move(ct1)));

  // Second schema defines ItemType
  std::vector<particle> p2;
  p2.emplace_back(
      element_decl(qname{ns_types, "name"}, qname{xs_ns, "string"}));
  auto seq2 = model_group(compositor_kind::sequence, std::move(p2));
  content_type ct2(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq2)));

  schema s2;
  s2.set_target_namespace(ns_types);
  s2.add_complex_type(
      complex_type(qname{ns_types, "ItemType"}, false, false, std::move(ct2)));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 2);
  // Both should use short namespace names
  CHECK(files[0].namespaces[0].name == "order");
  CHECK(files[1].namespaces[0].name == "types");

  // The order schema's struct should reference types::item_type,
  // not example::com::types::item_type
  cpp_writer writer;
  auto code = writer.write(files[0]);
  INFO("Generated code:\n" << code);
  CHECK(code.find("types::item_type") != std::string::npos);
  CHECK(code.find("example::com::types") == std::string::npos);
}

// TDD step 3: Built-in type lookup
TEST_CASE("builtin type lookup via type_map", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // A complex type with a sequence containing an xs:string element
  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{xs_ns, "value"}, qname{xs_ns, "string"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MyType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "my_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "value");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::string");
}

// TDD step 4: Simple type with enumeration -> cpp_enum
TEST_CASE("simple type enumeration generates enum class", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.enumeration = {"Red", "Green", "Blue"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "Color"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* e = find_enum(files[0], "color");
  REQUIRE(e != nullptr);
  REQUIRE(e->values.size() == 3);
  CHECK(e->values[0].name == "red");
  CHECK(e->values[0].xml_value == "Red");
  CHECK(e->values[1].name == "green");
  CHECK(e->values[1].xml_value == "Green");
  CHECK(e->values[2].name == "blue");
  CHECK(e->values[2].xml_value == "Blue");
}

// TDD step 5: Simple type list -> type alias to vector
TEST_CASE("simple type list generates vector alias", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.add_simple_type(simple_type(qname{"http://example.com/test", "StringList"},
                                simple_type_variety::list, qname{}, {},
                                qname{xs_ns, "string"}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* a = find_alias(files[0], "string_list");
  REQUIRE(a != nullptr);
  CHECK(a->target == "std::vector<std::string>");
}

// TDD step 6: Simple type union -> type alias to variant
TEST_CASE("simple type union generates variant alias", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.add_simple_type(simple_type(qname{"http://example.com/test", "StringOrInt"},
                                simple_type_variety::union_type, qname{}, {},
                                std::nullopt,
                                {qname{xs_ns, "string"}, qname{xs_ns, "int"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* a = find_alias(files[0], "string_or_int");
  REQUIRE(a != nullptr);
  CHECK(a->target == "std::variant<std::string, int32_t>");
}

// TDD step 7: Simple type atomic restriction (no enum) -> type alias
TEST_CASE("simple type atomic restriction generates alias", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.add_simple_type(simple_type(qname{"http://example.com/test", "MyString"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* a = find_alias(files[0], "my_string");
  REQUIRE(a != nullptr);
  CHECK(a->target == "std::string");
}

// TDD step 8: Complex type with sequence -> struct with fields in order
TEST_CASE("complex type sequence generates struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "age"},
                                      qname{xs_ns, "int"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "person_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "name");
  CHECK(st->fields[0].type == "std::string");
  CHECK(st->fields[1].name == "age");
  CHECK(st->fields[1].type == "int32_t");
}

// TDD step 9: Complex type with choice -> struct with variant field
TEST_CASE("complex type choice generates variant field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "id"},
                                      qname{xs_ns, "int"}));
  model_group choice(compositor_kind::choice, std::move(particles));

  content_type ct(content_kind::element_only,
                  complex_content(qname{}, derivation_method::restriction,
                                  std::move(choice)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "IdentifierType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "identifier_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 1);
  CHECK(st->fields[0].name == "choice");
  CHECK(st->fields[0].type == "std::variant<std::string, int32_t>");
}

// TDD step 10: Complex type with all -> struct with fields
TEST_CASE("complex type all generates struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "y"}, qname{xs_ns, "int"}));
  model_group all(compositor_kind::all, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(all)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "PointType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "point_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "x");
  CHECK(st->fields[1].name == "y");
}

// TDD step 11: Required attribute -> T field
TEST_CASE("required attribute generates plain field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "id"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ItemType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "id");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::string");
}

// TDD step 12: Optional attribute -> std::optional<T>
TEST_CASE("optional attribute generates optional field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "tag"}, qname{xs_ns, "string"}, false, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ItemType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "tag");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::optional<std::string>");
}

// TDD step 13: Optional element (0,1) -> std::optional<T>
TEST_CASE("optional element generates optional field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "note"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ItemType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "note");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::optional<std::string>");
}

// TDD step 14: Unbounded element -> std::vector<T>
TEST_CASE("unbounded element generates vector field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "list_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "item");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<std::string>");
}

// TDD step 15: Nillable element -> std::optional<T>
TEST_CASE("nillable element generates optional field", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "value"},
                                      qname{xs_ns, "int"},
                                      true)); // nillable=true
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "NillableType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "nillable_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "value");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::optional<int32_t>");
}

// TDD step 16: xs:any wildcard -> vector<any_element>
TEST_CASE("any wildcard generates any_element vector", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(wildcard{});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ExtType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "ext_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "any");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<xb::any_element>");
}

// TDD step 17: xs:anyAttribute -> vector<any_attribute>
TEST_CASE("any attribute wildcard generates any_attribute vector",
          "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ExtType"},
                                  false, false, std::move(ct), {}, // attributes
                                  {},           // attribute_group_refs
                                  wildcard{})); // attribute_wildcard

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "ext_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "any_attribute");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<xb::any_attribute>");
}

// TDD step 18: Element ref -> resolved to referenced element's type
TEST_CASE("element ref resolves to referenced type", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Global element declaration
  s.add_element(element_decl(qname{"http://example.com/test", "Name"},
                             qname{xs_ns, "string"}));

  // Complex type referencing the element
  std::vector<particle> particles;
  particles.emplace_back(element_ref{qname{"http://example.com/test", "Name"}});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "person_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "name");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::string");
}

// TDD step 19: Group ref -> particles inlined
TEST_CASE("group ref inlines particles", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Model group definition
  std::vector<particle> group_particles;
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "y"}, qname{xs_ns, "int"}));
  s.add_model_group_def(model_group_def(
      qname{"http://example.com/test", "CoordGroup"},
      model_group(compositor_kind::sequence, std::move(group_particles))));

  // Complex type referencing the group
  std::vector<particle> particles;
  particles.emplace_back(
      group_ref{qname{"http://example.com/test", "CoordGroup"}});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "PointType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "point_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "x");
  CHECK(st->fields[1].name == "y");
}

// TDD step 20: Attribute group ref -> attributes inlined
TEST_CASE("attribute group ref inlines attributes", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Attribute group definition
  std::vector<attribute_use> group_attrs;
  group_attrs.push_back(
      {qname{"", "id"}, qname{xs_ns, "string"}, true, {}, {}});
  group_attrs.push_back(
      {qname{"", "name"}, qname{xs_ns, "string"}, false, {}, {}});
  s.add_attribute_group_def(attribute_group_def(
      qname{"http://example.com/test", "CommonAttrs"}, std::move(group_attrs)));

  // Complex type referencing the attribute group
  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_group_ref> attr_group_refs;
  attr_group_refs.push_back({qname{"http://example.com/test", "CommonAttrs"}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ItemType"},
                                  false, false, std::move(ct),
                                  {}, // direct attributes
                                  std::move(attr_group_refs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "id");
  CHECK(st->fields[0].type == "std::string");
  CHECK(st->fields[1].name == "name");
  CHECK(st->fields[1].type == "std::optional<std::string>");
}

// TDD step 21: Multi-schema namespace mapping
TEST_CASE("multi-schema generates multiple files", "[codegen]") {
  schema s1;
  s1.set_target_namespace("http://example.com/types");
  s1.add_simple_type(simple_type(qname{"http://example.com/types", "ID"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "string"}));

  schema s2;
  s2.set_target_namespace("http://example.com/order");
  s2.add_simple_type(simple_type(qname{"http://example.com/order", "OrderID"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "string"}));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  CHECK(files.size() == 2);
}

// TDD step 22: Include dependencies
TEST_CASE("cross-namespace type reference generates include", "[codegen]") {
  schema s1;
  s1.set_target_namespace("http://example.com/types");
  s1.add_simple_type(simple_type(qname{"http://example.com/types", "Amount"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "decimal"}));

  schema s2;
  s2.set_target_namespace("http://example.com/order");
  s2.add_import(schema_import{"http://example.com/types", ""});

  // Complex type in schema 2 using type from schema 1
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/order", "total"},
                   qname{"http://example.com/types", "Amount"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s2.add_complex_type(
      complex_type(qname{"http://example.com/order", "OrderType"}, false, false,
                   std::move(ct)));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 2);

  // Find the order file and check for include of types file
  const cpp_file* order_file = nullptr;
  for (const auto& f : files) {
    for (const auto& ns : f.namespaces) {
      for (const auto& decl : ns.declarations) {
        if (auto* st = std::get_if<cpp_struct>(&decl)) {
          if (st->name == "order_type") {
            order_file = &f;
            break;
          }
        }
      }
    }
  }
  REQUIRE(order_file != nullptr);

  bool has_types_include = false;
  for (const auto& inc : order_file->includes) {
    if (inc.path.find("types") != std::string::npos) has_types_include = true;
  }
  CHECK(has_types_include);
}

// ===== Group 3: Advanced Translation =====

// TDD step 1: complexContent extension -> flattened struct
TEST_CASE("complex content extension flattens base fields", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Base type: has a 'name' field
  std::vector<particle> base_particles;
  base_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "name"}, qname{xs_ns, "string"}));
  model_group base_seq(compositor_kind::sequence, std::move(base_particles));

  content_type base_ct(content_kind::element_only,
                       complex_content(qname{}, derivation_method::restriction,
                                       std::move(base_seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, std::move(base_ct)));

  // Derived type: extends BaseType, adds 'age' field
  std::vector<particle> derived_particles;
  derived_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "age"}, qname{xs_ns, "int"}));
  model_group derived_seq(compositor_kind::sequence,
                          std::move(derived_particles));

  content_type derived_ct(
      content_kind::element_only,
      complex_content(qname{"http://example.com/test", "BaseType"},
                      derivation_method::extension, std::move(derived_seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "DerivedType"}, false,
                   false, std::move(derived_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "derived_type");
  REQUIRE(st != nullptr);
  // Should have both base and derived fields (flattened)
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "name");
  CHECK(st->fields[0].type == "std::string");
  CHECK(st->fields[1].name == "age");
  CHECK(st->fields[1].type == "int32_t");
}

// TDD step 2: complexContent restriction -> struct with restricted fields
TEST_CASE("complex content restriction generates struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Base type with two fields
  std::vector<particle> base_particles;
  base_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  base_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "y"}, qname{xs_ns, "int"}));
  model_group base_seq(compositor_kind::sequence, std::move(base_particles));
  content_type base_ct(content_kind::element_only,
                       complex_content(qname{}, derivation_method::restriction,
                                       std::move(base_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, std::move(base_ct)));

  // Restricted type: only has 'x' field
  std::vector<particle> rest_particles;
  rest_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  model_group rest_seq(compositor_kind::sequence, std::move(rest_particles));
  content_type rest_ct(
      content_kind::element_only,
      complex_content(qname{"http://example.com/test", "BaseType"},
                      derivation_method::restriction, std::move(rest_seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "RestrictedType"}, false,
                   false, std::move(rest_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "restricted_type");
  REQUIRE(st != nullptr);
  // Should have only the restricted fields
  REQUIRE(st->fields.size() == 1);
  CHECK(st->fields[0].name == "x");
}

// TDD step 3: simpleContent extension -> struct with value + attrs
TEST_CASE("simple content extension generates value struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(
      content_kind::simple,
      simple_content{qname{xs_ns, "string"}, derivation_method::extension, {}});

  std::vector<attribute_use> attrs;
  attrs.push_back(
      {qname{"", "currency"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MoneyType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "money_type");
  REQUIRE(st != nullptr);
  // Should have 'value' field + attribute fields
  auto* vf = find_field(*st, "value");
  REQUIRE(vf != nullptr);
  CHECK(vf->type == "std::string");
  auto* cf = find_field(*st, "currency");
  REQUIRE(cf != nullptr);
  CHECK(cf->type == "std::string");
}

// TDD step 4: Anonymous types -> synthetic name
TEST_CASE("anonymous complex type gets synthetic name", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Element with anonymous complex type (name has _type suffix convention)
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  // Anonymous type named after the element: "item_type"
  s.add_complex_type(complex_type(qname{"http://example.com/test", "item_type"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
}

// TDD step 5: Default values -> field initializer
TEST_CASE("attribute default value becomes field initializer", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "count"}, qname{xs_ns, "int"}, false, "10", {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ItemType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "item_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "count");
  REQUIRE(f != nullptr);
  CHECK(f->default_value == "10");
}

// TDD step 6: Fixed values -> field initializer
TEST_CASE("attribute fixed value becomes field initializer", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "version"},
                   qname{xs_ns, "string"},
                   true,
                   {},
                   std::string("2.0")});

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "HeaderType"}, false, false,
                   std::move(ct), std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "header_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "version");
  REQUIRE(f != nullptr);
  CHECK(f->default_value == "\"2.0\"");
}

// TDD step 7: Abstract type + substitution group -> variant
TEST_CASE("substitution group generates variant", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Abstract base element
  s.add_element(element_decl(qname{"http://example.com/test", "Shape"},
                             qname{"http://example.com/test", "ShapeType"},
                             false, true)); // abstract=true

  // Concrete substitution members
  s.add_element(element_decl(qname{"http://example.com/test", "Circle"},
                             qname{"http://example.com/test", "CircleType"},
                             false, false, {}, {},
                             qname{"http://example.com/test", "Shape"}));

  s.add_element(element_decl(qname{"http://example.com/test", "Square"},
                             qname{"http://example.com/test", "SquareType"},
                             false, false, {}, {},
                             qname{"http://example.com/test", "Shape"}));

  // Types for the substitution members
  content_type empty_ct;
  empty_ct.kind = content_kind::empty;

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ShapeType"},
                                  true, false, content_type{}));

  std::vector<particle> circle_particles;
  circle_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "radius"}, qname{xs_ns, "double"}));
  model_group circle_seq(compositor_kind::sequence,
                         std::move(circle_particles));
  content_type circle_ct(content_kind::element_only,
                         complex_content(qname{},
                                         derivation_method::restriction,
                                         std::move(circle_seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "CircleType"}, false, false,
                   std::move(circle_ct)));

  std::vector<particle> square_particles;
  square_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "side"}, qname{xs_ns, "double"}));
  model_group square_seq(compositor_kind::sequence,
                         std::move(square_particles));
  content_type square_ct(content_kind::element_only,
                         complex_content(qname{},
                                         derivation_method::restriction,
                                         std::move(square_seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "SquareType"}, false, false,
                   std::move(square_ct)));

  // Complex type using the abstract element ref
  std::vector<particle> container_particles;
  container_particles.emplace_back(
      element_ref{qname{"http://example.com/test", "Shape"}},
      occurrence{1, unbounded});
  model_group container_seq(compositor_kind::sequence,
                            std::move(container_particles));
  content_type container_ct(content_kind::element_only,
                            complex_content(qname{},
                                            derivation_method::restriction,
                                            std::move(container_seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "DrawingType"}, false,
                   false, std::move(container_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "drawing_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 1);
  // The field should be a vector of variant of concrete types
  CHECK(st->fields[0].type.find("std::vector<std::variant<") !=
        std::string::npos);
  CHECK(st->fields[0].type.find("circle_type") != std::string::npos);
  CHECK(st->fields[0].type.find("square_type") != std::string::npos);
}

// TDD step 8: Recursive type (self-referencing) -> unique_ptr
TEST_CASE("recursive self-reference uses unique_ptr", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // A tree node that references itself
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "value"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "left"},
                   qname{"http://example.com/test", "TreeNode"}),
      occurrence{0, 1});
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "right"},
                   qname{"http://example.com/test", "TreeNode"}),
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "TreeNode"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "tree_node");
  REQUIRE(st != nullptr);
  auto* left = find_field(*st, "left");
  REQUIRE(left != nullptr);
  CHECK(left->type == "std::unique_ptr<tree_node>");
  auto* right = find_field(*st, "right");
  REQUIRE(right != nullptr);
  CHECK(right->type == "std::unique_ptr<tree_node>");
}

// TDD step 9: Recursive via vector -> no unique_ptr needed
TEST_CASE("recursive via vector uses plain vector", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "children"},
                   qname{"http://example.com/test", "FolderType"}),
      occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "FolderType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "folder_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "children");
  REQUIRE(f != nullptr);
  // unique_ptr breaks the recursion; vector requires complete types
  CHECK(f->type == "std::vector<std::unique_ptr<folder_type>>");
}

// TDD step 10: Mixed content
TEST_CASE("mixed content generates variant vector", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "bold"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "italic"}, qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::mixed,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "RichTextType"}, false,
                   true, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "rich_text_type");
  REQUIRE(st != nullptr);
  // Mixed content should have a single content field
  auto* f = find_field(*st, "content");
  REQUIRE(f != nullptr);
  CHECK(f->type.find("std::vector<std::variant<std::string") !=
        std::string::npos);
}

// TDD step 11: Element default value -> field initializer
TEST_CASE("element default value becomes field initializer", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "priority"},
                   qname{xs_ns, "int"}, false, false,
                   std::string("5"))); // default_value = "5"
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "TaskType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "task_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "priority");
  REQUIRE(f != nullptr);
  CHECK(f->default_value == "5");
}

// ===== Group 2: Serialization Codegen =====

// Serialization TDD step 1: Complex type with sequence -> write_ function
TEST_CASE("codegen generates write function for sequence type",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "age"},
                                      qname{xs_ns, "int"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "write_person_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "void");
  CHECK(fn->parameters.find("const person_type&") != std::string::npos);
  CHECK(fn->parameters.find("xb::xml_writer&") != std::string::npos);
  // Body should contain element writes for each element
  CHECK(fn->body.find("writer.start_element") != std::string::npos);
  CHECK(fn->body.find("\"name\"") != std::string::npos);
  CHECK(fn->body.find("\"age\"") != std::string::npos);
}

// Serialization TDD step 2: Required element -> unconditional write_simple
TEST_CASE("write function required element is unconditional",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_simple");
  REQUIRE(fn != nullptr);
  // Required element: no "if" guard
  CHECK(fn->body.find("writer.start_element") != std::string::npos);
  CHECK(fn->body.find("xb::format(value.name)") != std::string::npos);
}

// Serialization TDD step 3: Optional element -> conditional write
TEST_CASE("write function optional element is conditional",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "note"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "WithOpt"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_with_opt");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("if (value.note)") != std::string::npos);
}

// Serialization TDD step 4: Unbounded element -> for loop
TEST_CASE("write function unbounded element uses for loop",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_list_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("for (") != std::string::npos);
  CHECK(fn->body.find("value.item") != std::string::npos);
}

// Serialization TDD step 5: Required attribute -> writer.attribute()
TEST_CASE("write function required attribute", "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "id"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "WithAttr"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_with_attr");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("writer.attribute(") != std::string::npos);
  CHECK(fn->body.find("xb::format(value.id)") != std::string::npos);
}

// Serialization TDD step 6: Optional attribute -> conditional
TEST_CASE("write function optional attribute is conditional",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "tag"}, qname{xs_ns, "string"}, false, {}, {}});

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "WithOptAttr"}, false,
                   false, std::move(ct), std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_with_opt_attr");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("if (value.tag)") != std::string::npos);
}

// Serialization TDD step 7: Enum attribute -> to_string
TEST_CASE("write function enum attribute uses to_string",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.enumeration = {"Buy", "Sell"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "SideType"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/test", "SideType"},
                   true,
                   {},
                   {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "WithEnum"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_with_enum");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("to_string(value.side)") != std::string::npos);
}

// Serialization TDD step 8: Choice (variant) -> std::visit
TEST_CASE("write function choice uses std::visit", "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "text"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "code"},
                                      qname{xs_ns, "int"}));
  model_group choice(compositor_kind::choice, std::move(particles));

  content_type ct(content_kind::element_only,
                  complex_content(qname{}, derivation_method::restriction,
                                  std::move(choice)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ChoiceType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_choice_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("std::visit") != std::string::npos);
}

// Serialization TDD step 9: Simple content -> writer.characters()
TEST_CASE("write function simple content uses characters",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(
      content_kind::simple,
      simple_content{qname{xs_ns, "string"}, derivation_method::extension, {}});

  std::vector<attribute_use> attrs;
  attrs.push_back(
      {qname{"", "currency"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MoneyType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_money_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("writer.characters(") != std::string::npos);
  CHECK(fn->body.find("value.value") != std::string::npos);
}

// Serialization TDD step 10: Extension -> writes base + derived fields
TEST_CASE("write function extension writes base and derived fields",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Base type
  std::vector<particle> base_particles;
  base_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "name"}, qname{xs_ns, "string"}));
  model_group base_seq(compositor_kind::sequence, std::move(base_particles));
  content_type base_ct(content_kind::element_only,
                       complex_content(qname{}, derivation_method::restriction,
                                       std::move(base_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, std::move(base_ct)));

  // Derived type
  std::vector<particle> derived_particles;
  derived_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "age"}, qname{xs_ns, "int"}));
  model_group derived_seq(compositor_kind::sequence,
                          std::move(derived_particles));
  content_type derived_ct(
      content_kind::element_only,
      complex_content(qname{"http://example.com/test", "BaseType"},
                      derivation_method::extension, std::move(derived_seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "DerivedType"}, false,
                   false, std::move(derived_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_derived_type");
  REQUIRE(fn != nullptr);
  // Should write both base field 'name' and derived field 'age'
  CHECK(fn->body.find("value.name") != std::string::npos);
  CHECK(fn->body.find("value.age") != std::string::npos);
}

// Serialization TDD step 11: Wildcard (xs:any) -> any_element write
TEST_CASE("write function wildcard delegates to any_element write",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(wildcard{});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ExtType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_ext_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find(".write(writer)") != std::string::npos);
}

// Serialization TDD step 12: Recursive type -> null check + dereference
TEST_CASE("write function recursive type checks null",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "value"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "left"},
                   qname{"http://example.com/test", "TreeNode"}),
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "TreeNode"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_tree_node");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("if (value.left)") != std::string::npos);
  CHECK(fn->body.find("write_tree_node(*value.left") != std::string::npos);
}

// ===== Group 3: Deserialization Codegen =====

// Deserialization TDD step 1: Complex type with sequence -> read_ function
TEST_CASE("codegen generates read function for sequence type",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "age"},
                                      qname{xs_ns, "int"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "read_person_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "person_type");
  CHECK(fn->parameters.find("xb::xml_reader&") != std::string::npos);
  // Body should dispatch by element name
  CHECK(fn->body.find("reader.name()") != std::string::npos);
  CHECK(fn->body.find("\"name\"") != std::string::npos);
  CHECK(fn->body.find("\"age\"") != std::string::npos);
  CHECK(fn->body.find("read_simple") != std::string::npos);
}

// Deserialization TDD step 2: Required element
TEST_CASE("read function required element assigns field",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_simple");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("result.name = xb::read_simple<std::string>(reader)") !=
        std::string::npos);
}

// Deserialization TDD step 3: Unbounded element -> push_back
TEST_CASE("read function unbounded element uses push_back",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_list_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("result.item.push_back(") != std::string::npos);
}

// Deserialization TDD step 4: Required attribute
TEST_CASE("read function required attribute parses from attr",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "id"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "WithAttr"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_with_attr");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("result.id = xb::parse<std::string>") !=
        std::string::npos);
  CHECK(fn->body.find("attribute_value") != std::string::npos);
}

// Deserialization TDD step 5: Optional attribute
TEST_CASE("read function optional attribute checks empty",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "tag"}, qname{xs_ns, "string"}, false, {}, {}});

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "WithOptAttr"}, false,
                   false, std::move(ct), std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_with_opt_attr");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("if (!") != std::string::npos);
  CHECK(fn->body.find(".empty()") != std::string::npos);
}

// Deserialization TDD step 6: Enum attribute -> from_string
TEST_CASE("read function enum attribute uses from_string",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.enumeration = {"Buy", "Sell"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "SideType"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/test", "SideType"},
                   true,
                   {},
                   {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "WithEnum"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_with_enum");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("_from_string(") != std::string::npos);
}

// Deserialization TDD step 7: Choice -> element name selects variant
TEST_CASE("read function choice dispatches by element name",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "text"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "code"},
                                      qname{xs_ns, "int"}));
  model_group choice(compositor_kind::choice, std::move(particles));

  content_type ct(content_kind::element_only,
                  complex_content(qname{}, derivation_method::restriction,
                                  std::move(choice)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ChoiceType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_choice_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("result.choice =") != std::string::npos);
  CHECK(fn->body.find("\"text\"") != std::string::npos);
  CHECK(fn->body.find("\"code\"") != std::string::npos);
}

// Deserialization TDD step 8: Simple content -> parse from text
TEST_CASE("read function simple content parses text",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(
      content_kind::simple,
      simple_content{qname{xs_ns, "string"}, derivation_method::extension, {}});

  std::vector<attribute_use> attrs;
  attrs.push_back(
      {qname{"", "currency"}, qname{xs_ns, "string"}, true, {}, {}});

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MoneyType"},
                                  false, false, std::move(ct),
                                  std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_money_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("result.value = xb::parse<") != std::string::npos);
  CHECK(fn->body.find("xb::read_text(reader)") != std::string::npos);
}

// Deserialization TDD step 9: Unknown elements -> skip_element
TEST_CASE("read function skips unknown elements",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_simple");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::skip_element(reader)") != std::string::npos);
}

// Deserialization TDD step 10: Recursive type -> make_unique
TEST_CASE("read function recursive type uses make_unique",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "value"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "left"},
                   qname{"http://example.com/test", "TreeNode"}),
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "TreeNode"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_tree_node");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("std::make_unique<tree_node>") != std::string::npos);
  CHECK(fn->body.find("read_tree_node(reader)") != std::string::npos);
}

// Deserialization TDD step 11: Wildcard -> any_element(reader)
TEST_CASE("read function wildcard uses any_element",
          "[codegen][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(wildcard{});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ExtType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_ext_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::any_element(reader)") != std::string::npos);
}

// ===== Group: Split Mode =====

TEST_CASE("split mode produces two files per namespace", "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(files.size() == 2);

  // One header, one source
  bool found_header = false;
  bool found_source = false;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) found_header = true;
    if (f.kind == file_kind::source) found_source = true;
  }
  CHECK(found_header);
  CHECK(found_source);
}

TEST_CASE("split mode header has file_kind::header", "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_file* hpp = nullptr;
  const cpp_file* cpp = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) hpp = &f;
    if (f.kind == file_kind::source) cpp = &f;
  }
  REQUIRE(hpp != nullptr);
  REQUIRE(cpp != nullptr);
  CHECK(hpp->filename.find(".hpp") != std::string::npos);
  CHECK(cpp->filename.find(".cpp") != std::string::npos);
}

TEST_CASE("split mode read/write functions are not inline",
          "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Find the header file and check functions are non-inline
  const cpp_file* hpp = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) hpp = &f;
  }
  REQUIRE(hpp != nullptr);

  auto* read_fn = find_function(*hpp, "read_simple");
  auto* write_fn = find_function(*hpp, "write_simple");
  REQUIRE(read_fn != nullptr);
  REQUIRE(write_fn != nullptr);
  CHECK_FALSE(read_fn->is_inline);
  CHECK_FALSE(write_fn->is_inline);
}

TEST_CASE("split mode header omits runtime includes", "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_file* hpp = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) hpp = &f;
  }
  REQUIRE(hpp != nullptr);

  // Header includes xml_reader/xml_writer (needed for declaration parameter
  // types) but NOT xml_value/xml_io (only needed for function bodies)
  bool found_reader = false;
  bool found_writer = false;
  for (const auto& inc : hpp->includes) {
    if (inc.path.find("xml_reader") != std::string::npos) found_reader = true;
    if (inc.path.find("xml_writer") != std::string::npos) found_writer = true;
    CHECK(inc.path.find("xml_value") == std::string::npos);
    CHECK(inc.path.find("xml_io") == std::string::npos);
  }
  CHECK(found_reader);
  CHECK(found_writer);
}

TEST_CASE("split mode source includes self header and runtime",
          "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_file* cpp_f = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::source) cpp_f = &f;
  }
  REQUIRE(cpp_f != nullptr);

  // Source should include the self header
  bool has_self = false;
  bool has_runtime = false;
  for (const auto& inc : cpp_f->includes) {
    if (inc.path.find("test.hpp") != std::string::npos) has_self = true;
    if (inc.path.find("xml_reader") != std::string::npos ||
        inc.path.find("xml_io") != std::string::npos)
      has_runtime = true;
  }
  CHECK(has_self);
  CHECK(has_runtime);
}

TEST_CASE("header_only mode produces one file unchanged", "[codegen][split]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::header_only;
  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  CHECK(files[0].kind == file_kind::header);

  // Functions should be inline
  auto* fn = find_function(files[0], "read_simple");
  REQUIRE(fn != nullptr);
  CHECK(fn->is_inline);
}

// ===== Group: File-per-type Mode =====

TEST_CASE("file_per_type produces per-type headers + umbrella + source",
          "[codegen][file_per_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  // Enum type
  facet_set facets;
  facets.enumeration = {"Red", "Green", "Blue"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "Color"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, facets));

  // Two complex types
  std::vector<particle> p1;
  p1.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs, "int"}));
  model_group seq1(compositor_kind::sequence, std::move(p1));
  content_type ct1(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq1)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "PointType"},
                                  false, false, std::move(ct1)));

  std::vector<particle> p2;
  p2.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                               qname{xs, "string"}));
  model_group seq2(compositor_kind::sequence, std::move(p2));
  content_type ct2(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq2)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "LabelType"},
                                  false, false, std::move(ct2)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Should have: color.hpp, point_type.hpp, label_type.hpp, test.hpp
  // (umbrella), test.cpp
  int header_count = 0;
  int source_count = 0;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) ++header_count;
    if (f.kind == file_kind::source) ++source_count;
  }
  // 3 per-type headers + 1 umbrella = 4 headers, 1 source
  CHECK(header_count == 4);
  CHECK(source_count == 1);
}

TEST_CASE("file_per_type umbrella includes all per-type headers",
          "[codegen][file_per_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> p1;
  p1.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs, "int"}));
  model_group seq1(compositor_kind::sequence, std::move(p1));
  content_type ct1(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq1)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "PointType"},
                                  false, false, std::move(ct1)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Find umbrella (stem.hpp with no type-specific declarations)
  const cpp_file* umbrella = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header && f.filename == "test.hpp") umbrella = &f;
  }
  REQUIRE(umbrella != nullptr);

  // Umbrella should include the per-type header
  bool has_point = false;
  for (const auto& inc : umbrella->includes) {
    if (inc.path.find("test_point_type.hpp") != std::string::npos)
      has_point = true;
  }
  CHECK(has_point);
}

TEST_CASE("file_per_type source includes umbrella + runtime",
          "[codegen][file_per_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> p1;
  p1.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs, "int"}));
  model_group seq1(compositor_kind::sequence, std::move(p1));
  content_type ct1(content_kind::element_only,
                   complex_content(qname{}, derivation_method::restriction,
                                   std::move(seq1)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "PointType"},
                                  false, false, std::move(ct1)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_file* src = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::source) src = &f;
  }
  REQUIRE(src != nullptr);

  bool has_umbrella = false;
  bool has_runtime = false;
  for (const auto& inc : src->includes) {
    if (inc.path.find("test.hpp") != std::string::npos) has_umbrella = true;
    if (inc.path.find("xml_reader") != std::string::npos) has_runtime = true;
  }
  CHECK(has_umbrella);
  CHECK(has_runtime);
}

TEST_CASE("file_per_type per-type headers include their dependencies",
          "[codegen][file_per_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  // Enum type: Color
  facet_set facets;
  facets.enumeration = {"Red", "Green", "Blue"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "Color"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, facets));

  // Complex type with a field of type Color
  std::vector<particle> p;
  p.emplace_back(element_decl(qname{"http://example.com/test", "color"},
                              qname{"http://example.com/test", "Color"}));
  p.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                              qname{xs, "string"}));
  model_group seq(compositor_kind::sequence, std::move(p));
  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "ShapeType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Find the ShapeType per-type header
  const cpp_file* shape_header = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header &&
        f.filename.find("shape_type") != std::string::npos)
      shape_header = &f;
  }
  REQUIRE(shape_header != nullptr);

  // ShapeType references Color, so its header must include color's header
  bool has_color_include = false;
  for (const auto& inc : shape_header->includes) {
    if (inc.path.find("color") != std::string::npos) has_color_include = true;
  }
  CHECK(has_color_include);
}

TEST_CASE("file_per_type wrapped per-type headers include enum dependencies",
          "[codegen][file_per_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  // Enum type: Color
  facet_set facets;
  facets.enumeration = {"Red", "Green", "Blue"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "Color"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, facets));

  // Complex type with optional Color field
  std::vector<particle> p;
  p.emplace_back(element_decl(qname{"http://example.com/test", "color"},
                              qname{"http://example.com/test", "Color"}, 0, 1));
  model_group seq(compositor_kind::sequence, std::move(p));
  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "ShapeType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  opts.encapsulation = encapsulation_mode::wrapped;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Find the ShapeType per-type header
  const cpp_file* shape_header = nullptr;
  for (const auto& f : files) {
    if (f.kind == file_kind::header &&
        f.filename.find("shape_type") != std::string::npos)
      shape_header = &f;
  }
  REQUIRE(shape_header != nullptr);

  // ShapeType data struct references Color, so its header must include color
  bool has_color_include = false;
  for (const auto& inc : shape_header->includes) {
    if (inc.path.find("color") != std::string::npos) has_color_include = true;
  }
  CHECK(has_color_include);
}

// ===== Group: Open Content =====

TEST_CASE("open content: type with open content gets open_content field",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{
      open_content_mode::interleave,
      wildcard{
          wildcard_ns_constraint::other, {}, process_contents::lax, {}, {}}};

  s.add_complex_type(complex_type(qname{"http://example.com/test", "FlexType"},
                                  false, false, std::move(ct), {}, {}, {},
                                  std::move(oc)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "flex_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "open_content");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<xb::any_element>");
}

TEST_CASE("open content: type with explicit wildcard + open content: no "
          "duplicate open_content field",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(wildcard{});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{open_content_mode::interleave, wildcard{}};

  s.add_complex_type(complex_type(qname{"http://example.com/test", "DupType"},
                                  false, false, std::move(ct), {}, {}, {},
                                  std::move(oc)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "dup_type");
  REQUIRE(st != nullptr);
  // Should have 'any' field from wildcard, but no 'open_content' field
  auto* any_f = find_field(*st, "any");
  CHECK(any_f != nullptr);
  auto* oc_f = find_field(*st, "open_content");
  CHECK(oc_f == nullptr);
}

TEST_CASE("open content: defaultOpenContent adds field to type without own "
          "openContent",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.set_default_open_content(
      open_content{open_content_mode::interleave, wildcard{}});

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "DefType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "def_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "open_content");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<xb::any_element>");
}

TEST_CASE("open content: mode=none opts out of schema default",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.set_default_open_content(
      open_content{open_content_mode::interleave, wildcard{}});

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{open_content_mode::none, wildcard{}};

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ClosedType"}, false, false,
                   std::move(ct), {}, {}, {}, std::move(oc)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "closed_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "open_content");
  CHECK(f == nullptr);
}

TEST_CASE("open content: appliesToEmpty=false, empty type: no open_content "
          "field",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.set_default_open_content(
      open_content{open_content_mode::interleave, wildcard{}}, false);

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(complex_type(qname{"http://example.com/test", "EmptyType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "empty_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "open_content");
  CHECK(f == nullptr);
}

TEST_CASE("empty type: write function parameters are maybe_unused",
          "[codegen][empty_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(complex_type(qname{"http://example.com/test", "EmptyType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "write_empty_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.empty());
  CHECK(fn->parameters.find("[[maybe_unused]]") != std::string::npos);
}

TEST_CASE("empty type: read function reader parameter is maybe_unused",
          "[codegen][empty_type]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(complex_type(qname{"http://example.com/test", "EmptyType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "read_empty_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->parameters.find("[[maybe_unused]]") != std::string::npos);
}

TEST_CASE("open content: appliesToEmpty=true, empty type: gets open_content "
          "field",
          "[codegen][open_content]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.set_default_open_content(
      open_content{open_content_mode::interleave, wildcard{}}, true);

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "EmptyOpenType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "empty_open_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "open_content");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<xb::any_element>");
}

// ===== Open Content: Serialization & Deserialization =====

TEST_CASE("open content: read function captures into open_content field",
          "[codegen][open_content][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{
      open_content_mode::interleave,
      wildcard{
          wildcard_ns_constraint::other, {}, process_contents::lax, {}, {}}};

  s.add_complex_type(complex_type(qname{"http://example.com/test", "FlexType"},
                                  false, false, std::move(ct), {}, {}, {},
                                  std::move(oc)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_flex_type");
  REQUIRE(fn != nullptr);
  // Should capture unknown elements into open_content, not skip_element
  CHECK(fn->body.find(
            "result.open_content.emplace_back(xb::any_element(reader))") !=
        std::string::npos);
  CHECK(fn->body.find("xb::skip_element(reader)") == std::string::npos);
}

TEST_CASE("open content: read function without open content still skips",
          "[codegen][open_content][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "PlainType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_plain_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::skip_element(reader)") != std::string::npos);
  CHECK(fn->body.find("open_content") == std::string::npos);
}

TEST_CASE("open content: write function writes open_content elements",
          "[codegen][open_content][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "data"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{
      open_content_mode::suffix,
      wildcard{wildcard_ns_constraint::any, {}, process_contents::lax, {}, {}}};

  s.add_complex_type(complex_type(qname{"http://example.com/test", "FlexType"},
                                  false, false, std::move(ct), {}, {}, {},
                                  std::move(oc)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_flex_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("for (const auto& e : value.open_content)") !=
        std::string::npos);
  CHECK(fn->body.find("e.write(writer)") != std::string::npos);
}

TEST_CASE("open content: empty type with open content gets read loop",
          "[codegen][open_content][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.set_default_open_content(
      open_content{open_content_mode::interleave, wildcard{}}, true);

  content_type ct;
  ct.kind = content_kind::empty;

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "EmptyOpenType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_empty_open_type");
  REQUIRE(fn != nullptr);
  // Should have a read loop that captures unknown elements
  CHECK(fn->body.find("reader.read()") != std::string::npos);
  CHECK(fn->body.find(
            "result.open_content.emplace_back(xb::any_element(reader))") !=
        std::string::npos);
}

// ===== Conditional Type Assignment: Type Generation =====

TEST_CASE("CTA element with 2 alternatives generates variant field",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'car'"),
       qname{"http://example.com/test", "CarType"}},
      {std::string("@kind = 'truck'"),
       qname{"http://example.com/test", "TruckType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "vehicle"},
      qname{"http://example.com/test", "VehicleType"}, false, false,
      std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  // Add the complex types so resolver can resolve them
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "VehicleType"}, false,
                   false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "CarType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "TruckType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "vehicle");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::variant<car_type, truck_type>");
}

TEST_CASE("CTA element with alternatives + default: all types in variant",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a'"), qname{"http://example.com/test", "AType"}},
      {std::string("@kind = 'b'"), qname{"http://example.com/test", "BType"}},
      {std::nullopt, qname{"http://example.com/test", "BaseType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "item"},
                   qname{"http://example.com/test", "BaseType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "item");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::variant<a_type, b_type, base_type>");
}

TEST_CASE("CTA element optional occurrence wraps variant in optional",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@k = '1'"), qname{"http://example.com/test", "AType"}},
      {std::nullopt, qname{"http://example.com/test", "BType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{"http://example.com/test", "BType"},
                                      false, false, std::nullopt, std::nullopt,
                                      std::nullopt, std::move(alts)),
                         occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "item");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::optional<std::variant<a_type, b_type>>");
}

TEST_CASE("CTA element unbounded occurrence wraps variant in vector",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@k = '1'"), qname{"http://example.com/test", "AType"}},
      {std::nullopt, qname{"http://example.com/test", "BType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{"http://example.com/test", "BType"},
                                      false, false, std::nullopt, std::nullopt,
                                      std::nullopt, std::move(alts)),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "item");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<std::variant<a_type, b_type>>");
}

TEST_CASE("element without CTA alternatives: unchanged single type field",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "simple");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "name");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::string");
}

// --- Group 4: CTA serialization / deserialization ---

TEST_CASE("write function for CTA element uses std::visit dispatch",
          "[codegen][cta][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'car'"),
       qname{"http://example.com/test", "CarType"}},
      {std::string("@kind = 'truck'"),
       qname{"http://example.com/test", "TruckType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "vehicle"},
      qname{"http://example.com/test", "VehicleType"}, false, false,
      std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "VehicleType"}, false,
                   false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "CarType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "TruckType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_container_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("std::visit") != std::string::npos);
  CHECK(fn->body.find("car_type") != std::string::npos);
  CHECK(fn->body.find("truck_type") != std::string::npos);
  CHECK(fn->body.find("\"vehicle\"") != std::string::npos);
}

TEST_CASE("read function for CTA element dispatches on attribute value",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'car'"),
       qname{"http://example.com/test", "CarType"}},
      {std::string("@kind = 'truck'"),
       qname{"http://example.com/test", "TruckType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "vehicle"},
      qname{"http://example.com/test", "VehicleType"}, false, false,
      std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "VehicleType"}, false,
                   false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "CarType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "TruckType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("attribute_value") != std::string::npos);
  CHECK(fn->body.find("\"kind\"") != std::string::npos);
  CHECK(fn->body.find("\"car\"") != std::string::npos);
  CHECK(fn->body.find("\"truck\"") != std::string::npos);
  CHECK(fn->body.find("read_car_type") != std::string::npos);
  CHECK(fn->body.find("read_truck_type") != std::string::npos);
}

TEST_CASE("read function for CTA with default alternative has else branch",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a'"), qname{"http://example.com/test", "AType"}},
      {std::nullopt, qname{"http://example.com/test", "BaseType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "item"},
                   qname{"http://example.com/test", "BaseType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  // CTA dispatch on attribute value
  CHECK(fn->body.find("attribute_value") != std::string::npos);
  CHECK(fn->body.find("\"kind\"") != std::string::npos);
  CHECK(fn->body.find("read_a_type") != std::string::npos);
  // Default alternative generates else branch
  CHECK(fn->body.find("else {") != std::string::npos);
  CHECK(fn->body.find("read_base_type") != std::string::npos);
}

TEST_CASE("read function for CTA tests whose values hold = and !=",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a!=b'"),
       qname{"http://example.com/test", "AType"}},
      {std::string("@kind != 'x=y'"),
       qname{"http://example.com/test", "CType"}},
      {std::nullopt, qname{"http://example.com/test", "BaseType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "item"},
                   qname{"http://example.com/test", "BaseType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  for (const char* name : {"AType", "BaseType", "CType"}) {
    s.add_complex_type(complex_type(qname{"http://example.com/test", name},
                                    false, false, content_type{}));
  }
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("== \"a!=b\"") != std::string::npos);
  CHECK(fn->body.find("!= \"x=y\"") != std::string::npos);
  CHECK(fn->body.find("WARNING") == std::string::npos);
}

// --- Fix 2: Single-type deduplication ---

TEST_CASE("CTA all alternatives same type: unwrapped single type field",
          "[codegen][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Two alternatives that both resolve to the same type
  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a'"), qname{"http://example.com/test", "AType"}},
      {std::string("@kind = 'b'"), qname{"http://example.com/test", "AType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{"http://example.com/test", "AType"},
                                      false, false, std::nullopt, std::nullopt,
                                      std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  auto* f = find_field(*st, "item");
  REQUIRE(f != nullptr);
  // Single unique type should NOT be wrapped in variant
  CHECK(f->type == "a_type");
}

TEST_CASE("CTA all alternatives same type: write uses normal path",
          "[codegen][cta][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a'"), qname{"http://example.com/test", "AType"}},
      {std::string("@kind = 'b'"), qname{"http://example.com/test", "AType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{"http://example.com/test", "AType"},
                                      false, false, std::nullopt, std::nullopt,
                                      std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_container_type");
  REQUIRE(fn != nullptr);
  // Should NOT use std::visit — single type uses normal write path
  CHECK(fn->body.find("std::visit") == std::string::npos);
  CHECK(fn->body.find("write_a_type") != std::string::npos);
}

TEST_CASE("CTA all alternatives same type: read uses normal path",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind = 'a'"), qname{"http://example.com/test", "AType"}},
      {std::string("@kind = 'b'"), qname{"http://example.com/test", "AType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{"http://example.com/test", "AType"},
                                      false, false, std::nullopt, std::nullopt,
                                      std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  // Should NOT dispatch on attribute — single type uses normal read path
  CHECK(fn->body.find("attribute_value") == std::string::npos);
  CHECK(fn->body.find("read_a_type") != std::string::npos);
}

// A test outside the subset (src/lib/cta_test.hpp) is an error in the
// generator, as it is in the grammar of the validator.  The generator does
// not drop the alternative, because the generated reader would then choose a
// type that the validator does not choose.  Both give the same message.
TEST_CASE("CTA unsupported XPath: the generator and the grammar refuse it with "
          "one message",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // One supported, one unsupported XPath expression
  std::vector<type_alternative> alts = {
      {std::string("@kind = 'car'"),
       qname{"http://example.com/test", "CarType"}},
      {std::string("@a and @b"), qname{"http://example.com/test", "TruckType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "vehicle"},
      qname{"http://example.com/test", "VehicleType"}, false, false,
      std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "VehicleType"}, false,
                   false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "CarType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "TruckType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  const auto message_of = [](auto&& work) {
    try {
      work();
      return std::string();
    } catch (const std::invalid_argument& error) {
      return std::string(error.what());
    }
  };
  const auto generator_message = message_of([&] {
    codegen gen(ss, types);
    (void)gen.generate();
  });
  const auto grammar_message =
      message_of([&] { (void)validation::grammar::compile(ss); });

  CHECK(generator_message.find("not supported") != std::string::npos);
  CHECK(generator_message.find("@a and @b") != std::string::npos);
  CHECK(generator_message.find("@name = 'value'") != std::string::npos);
  CHECK(generator_message == grammar_message);
}

TEST_CASE("CTA default-only alternative: unconditional read",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Only a default alternative (no test expression)
  std::vector<type_alternative> alts = {
      {std::nullopt, qname{"http://example.com/test", "DefaultType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "item"},
                   qname{"http://example.com/test", "BaseType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "DefaultType"}, false,
                   false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  // Should read the default type unconditionally (else branch without if)
  CHECK(fn->body.find("read_default_type") != std::string::npos);
  // Should NOT have attribute_value dispatch since there are no test
  // expressions
  CHECK(fn->body.find("attribute_value") == std::string::npos);
}

// ===== Assertion validation function generation =====

TEST_CASE("complex type with assertion generates validate function",
          "[codegen][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "start"},
                                      qname{xs_ns, "int"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "end"},
                                      qname{xs_ns, "int"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(
      qname{"http://example.com/test", "DateRange"}, false, false,
      std::move(ct), {}, {}, std::nullopt, std::nullopt, {{"end >= start"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_date_range");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "bool");
  CHECK(fn->parameters.find("const date_range&") != std::string::npos);
  CHECK(fn->body.find("value.end >= value.start") != std::string::npos);
}

TEST_CASE("complex type without assertions: no validate function",
          "[codegen][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "x"},
                                      qname{xs_ns, "string"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "PlainType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_plain_type");
  CHECK(fn == nullptr);
}

TEST_CASE("complex type with multiple assertions: &&-chained",
          "[codegen][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "min"},
                                      qname{xs_ns, "int"}));
  particles.emplace_back(element_decl(qname{"http://example.com/test", "max"},
                                      qname{xs_ns, "int"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "RangeType"},
                                  false, false, std::move(ct), {}, {},
                                  std::nullopt, std::nullopt,
                                  {{"max >= min"}, {"min >= 0"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_range_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value.max >= value.min") != std::string::npos);
  CHECK(fn->body.find("value.min >= 0") != std::string::npos);
  CHECK(fn->body.find("&&") != std::string::npos);
}

TEST_CASE("simple type with assertion generates validate function",
          "[codegen][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  s.add_simple_type(simple_type(qname{"http://example.com/test", "PositiveInt"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, {}, std::nullopt, {},
                                {{"$value > 0"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_positive_int");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "bool");
  CHECK(fn->body.find("value > 0") != std::string::npos);
}

TEST_CASE("unsupported XPath in assertion: WARNING comment, returns true",
          "[codegen][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "x"},
                                      qname{xs_ns, "string"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "FancyType"},
                                  false, false, std::move(ct), {}, {},
                                  std::nullopt, std::nullopt,
                                  {{"fn:string-length($value) > 5"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_fancy_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("WARNING") != std::string::npos);
  CHECK(fn->body.find("return true") != std::string::npos);
  CHECK(fn->parameters.find("[[maybe_unused]]") != std::string::npos);
}

// ===== Facet validation: range facets =====

TEST_CASE("simple type with min_inclusive facet generates validate function",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_inclusive = "0";

  s.add_simple_type(simple_type(qname{"http://example.com/test", "NonNegInt"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_non_neg_int");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "bool");
  CHECK(fn->body.find("value >= xb::parse<xb::integer>(\"0\")") !=
        std::string::npos);
}

TEST_CASE("simple type with max_exclusive facet generates validate function",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.max_exclusive = "100";

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Under100"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "int"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_under100");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value < xb::parse<int32_t>(\"100\")") !=
        std::string::npos);
}

TEST_CASE("simple type with both min and max inclusive facets",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_inclusive = "1";
  facets.max_inclusive = "10";

  s.add_simple_type(simple_type(qname{"http://example.com/test", "OneToTen"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "int"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_one_to_ten");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value >= xb::parse<int32_t>(\"1\")") !=
        std::string::npos);
  CHECK(fn->body.find("value <= xb::parse<int32_t>(\"10\")") !=
        std::string::npos);
  CHECK(fn->body.find("&&") != std::string::npos);
}

TEST_CASE("simple type with range facet AND assertion: both present",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_inclusive = "0";

  s.add_simple_type(simple_type(qname{"http://example.com/test", "PosChecked"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets, std::nullopt,
                                {}, {{"$value > 0"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_pos_checked");
  REQUIRE(fn != nullptr);
  // Both assertion and facet should be present
  CHECK(fn->body.find("value > 0") != std::string::npos);
  CHECK(fn->body.find("value >= xb::parse<xb::integer>(\"0\")") !=
        std::string::npos);
  CHECK(fn->body.find("&&") != std::string::npos);
}

// ===== Facet validation: length facets =====

TEST_CASE("simple type with length facet generates validate function",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.length = 5;

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Code5"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_code5");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::format(value).size() == 5") != std::string::npos);
}

TEST_CASE("simple type with min_length facet generates validate function",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_length = 2;

  s.add_simple_type(simple_type(qname{"http://example.com/test", "AtLeast2"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_at_least2");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::format(value).size() >= 2") != std::string::npos);
}

TEST_CASE("simple type with max_length facet generates validate function",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.max_length = 10;

  s.add_simple_type(simple_type(qname{"http://example.com/test", "AtMost10"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_at_most10");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("xb::format(value).size() <= 10") != std::string::npos);
}

TEST_CASE("string type with length facet uses value.size() optimization",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.length = 3;

  s.add_simple_type(simple_type(qname{"http://example.com/test", "StrCode"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_str_code");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value.size() == 3") != std::string::npos);
  // Should NOT use xb::format for string types
  CHECK(fn->body.find("xb::format") == std::string::npos);
}

// ===== Facet validation: pattern facet =====

TEST_CASE("simple type with pattern facet generates regex_match check",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]{3}"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "CurrCode"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_curr_code");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("static const std::regex xb_pattern(\"^[A-Z]{3}$\");"
                      " return std::regex_match(value, xb_pattern);") !=
        std::string::npos);
}

TEST_CASE("non-string type with pattern uses xb::format", "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[0-9]+"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "DigitsOnly"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_digits_only");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("static const std::regex xb_pattern(\"^[0-9]+$\");"
                      " return std::regex_match(xb::format(value), "
                      "xb_pattern);") != std::string::npos);
}

// The patterns of one restriction step are alternatives (XSD 1.1 Part 2,
// 4.3.4.3): the generated check is true when at least one pattern matches.
TEST_CASE("several patterns of one step generate one check with an or",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]{3}", "[0-9]+"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Either"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_either");
  REQUIRE(fn != nullptr);
  const auto& body = fn->body;
  const auto first =
      body.find("static const std::regex xb_pattern(\"^[A-Z]{3}$\")");
  const auto second =
      body.find("static const std::regex xb_pattern(\"^[0-9]+$\")");
  REQUIRE(first != std::string::npos);
  REQUIRE(second != std::string::npos);
  CHECK(first < second);
  CHECK(body.find("}() || [&]") != std::string::npos);
}

TEST_CASE("several patterns of one step generate an or with RE2",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]{3}", "[0-9]+"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Either"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen_options opts;
  opts.pattern_engine = validation_engine::re2;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_either");
  REQUIRE(fn != nullptr);
  const auto& body = fn->body;
  const auto first =
      body.find("static const re2::RE2 xb_pattern(\"[A-Z]{3}\")");
  const auto second = body.find("static const re2::RE2 xb_pattern(\"[0-9]+\")");
  REQUIRE(first != std::string::npos);
  REQUIRE(second != std::string::npos);
  CHECK(first < second);
  CHECK(body.find("}() || [&]") != std::string::npos);
}

TEST_CASE("a single pattern generates no parentheses", "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]{3}"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "One"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_one");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("return [&]() { static const std::regex xb_pattern("
                      "\"^[A-Z]{3}$\"); return std::regex_match(value, "
                      "xb_pattern); }();") != std::string::npos);
  CHECK(fn->body.find("||") == std::string::npos);
}

TEST_CASE("pattern facet adds regex include to generated file",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]+"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "UpperOnly"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  bool has_regex_include = false;
  for (const auto& inc : files[0].includes) {
    if (inc.path == "<regex>") has_regex_include = true;
  }
  CHECK(has_regex_include);
}

TEST_CASE("pattern facet emits RE2 calls when validation_engine is re2",
          "[codegen][facet][security]") {
  // The default std::regex path is exercised above.  This case opts
  // into RE2-based validation and verifies (a) the generated body
  // calls re2::RE2::FullMatch, (b) the file includes <re2/re2.h>,
  // and (c) the file does NOT include <regex>.
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"[A-Z]+"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "UpperOnly"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen_options opts;
  opts.pattern_engine = validation_engine::re2;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Locate the validate_ function in the emitted declarations.
  const cpp_function* validate_fn = nullptr;
  for (const auto& ns : files[0].namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* fn = std::get_if<cpp_function>(&decl)) {
        if (fn->name.starts_with("validate_")) {
          validate_fn = fn;
          break;
        }
      }
    }
  }
  REQUIRE(validate_fn != nullptr);
  CHECK(validate_fn->body.find("re2::RE2::FullMatch") != std::string::npos);
  CHECK(validate_fn->body.find("std::regex") == std::string::npos);

  bool has_re2_include = false;
  bool has_regex_include = false;
  for (const auto& inc : files[0].includes) {
    if (inc.path == "<re2/re2.h>") has_re2_include = true;
    if (inc.path == "<regex>") has_regex_include = true;
  }
  CHECK(has_re2_include);
  CHECK_FALSE(has_regex_include);
}

TEST_CASE("the re2 dialect maps XSD escapes to RE2-friendly form",
          "[codegen][facet][security]") {
  // The translator is a private detail of codegen.cpp; here we
  // exercise it indirectly through the codegen pipeline.  An XSD
  // pattern using \i (XML name-start chars) or \c (XML name chars)
  // should compile under RE2 — the translator maps them to ASCII
  // approximations that RE2 accepts.
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {R"(\i\c*)"}; // legitimate XSD pattern for an XML name

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Name"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen_options opts;
  opts.pattern_engine = validation_engine::re2;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_function* validate_fn = nullptr;
  for (const auto& ns : files[0].namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* fn = std::get_if<cpp_function>(&decl)) {
        if (fn->name.starts_with("validate_")) {
          validate_fn = fn;
          break;
        }
      }
    }
  }
  REQUIRE(validate_fn != nullptr);
  // The translator replaces \i and \c with bracket character classes of
  // the XML 1.0 name characters (with the colon and the non-ASCII ranges);
  // the raw XSD escapes must NOT survive into the emitted code.
  CHECK(validate_fn->body.find("\\\\i") == std::string::npos);
  CHECK(validate_fn->body.find("\\\\c") == std::string::npos);
  CHECK(validate_fn->body.find("[\\\\x{3A}\\\\x{41}-\\\\x{5A}") !=
        std::string::npos);
  CHECK(validate_fn->body.find("\\\\x{10000}-\\\\x{EFFFF}") !=
        std::string::npos);
}

TEST_CASE("generated RE2 pattern: the dot, ^ and $ have the XSD meaning",
          "[codegen][facet][security]") {
  // XSD: the dot does not match \n and \r, and ^ and $ are characters.
  // RE2 reads ^ and $ as anchors, so the translation escapes them.
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.patterns = {"a.b$"};

  s.add_simple_type(simple_type(qname{"http://example.com/test", "Dot"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen_options opts;
  opts.pattern_engine = validation_engine::re2;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  const cpp_function* validate_fn = nullptr;
  for (const auto& ns : files[0].namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* fn = std::get_if<cpp_function>(&decl)) {
        if (fn->name.starts_with("validate_")) {
          validate_fn = fn;
          break;
        }
      }
    }
  }
  REQUIRE(validate_fn != nullptr);
  // In the C++ text of the code, each backslash of the pattern is doubled.
  CHECK(validate_fn->body.find("\"a[^\\\\n\\\\r]b\\\\$\"") !=
        std::string::npos);
}

// The std::regex engine reads the translation of the pattern too.  The
// translation gives the dot, ^ and $ their XSD meaning, and \d and \i their
// classes.  The raw pattern would give the anchors a wrong meaning.
namespace {

  // The body of the validate function that the generator makes for a string
  // type with the pattern `pattern`.
  std::string
  validate_body_for_pattern(const std::string& pattern,
                            validation_engine engine) {
    schema s;
    s.set_target_namespace("http://example.com/test");
    facet_set facets;
    facets.patterns = {pattern};
    s.add_simple_type(simple_type(qname{"http://example.com/test", "Shaped"},
                                  simple_type_variety::atomic,
                                  qname{xs_ns, "string"}, facets));
    auto ss = make_schema_set(std::move(s));
    auto types = default_types();
    codegen_options opts;
    opts.pattern_engine = engine;
    codegen gen(ss, types, opts);
    auto files = gen.generate();
    const auto* fn = find_function(files[0], "validate_shaped");
    REQUIRE(fn != nullptr);
    return fn->body;
  }

} // namespace

namespace {

  std::size_t
  count_of(const std::string& text, const std::string& part) {
    std::size_t count = 0;
    for (auto at = text.find(part); at != std::string::npos;
         at = text.find(part, at + part.size())) {
      ++count;
    }
    return count;
  }

} // namespace

TEST_CASE("generated pattern check: the engine object is a function-local "
          "static, so that a call does not build it again",
          "[codegen][facet]") {
  const std::vector<std::pair<validation_engine, std::string>> engines{
      {validation_engine::std_regex, "std::regex"},
      {validation_engine::re2, "re2::RE2"}};
  for (const auto& [engine, type] : engines) {
    INFO("engine type " << type);
    const auto body = validate_body_for_pattern("[a-c]+", engine);
    // Each construction of the engine object is a static declaration.
    CHECK(count_of(body, "static const " + type + " xb_pattern(") == 1);
    CHECK(count_of(body, type + " xb_pattern(") == 1);
    CHECK(count_of(body, type + "(") == 0);
  }
}

TEST_CASE("generated std::regex pattern: the dot, ^ and $ have the XSD meaning",
          "[codegen][facet][security]") {
  const auto body =
      validate_body_for_pattern("a.b$", validation_engine::std_regex);
  CHECK(body.find("xb_pattern(\"^a[^\\\\n\\\\r]b\\\\$$\")") !=
        std::string::npos);
}

TEST_CASE("generated std::regex pattern: \\d is the class of digits",
          "[codegen][facet][security]") {
  const auto body =
      validate_body_for_pattern("\\d+", validation_engine::std_regex);
  CHECK(body.find("\\\\d") == std::string::npos);
  CHECK(body.find("xb_pattern(\"^[\\\\x30-\\\\x39]+$\")") != std::string::npos);
}

TEST_CASE("the generator refuses the subtraction of a character class with "
          "each engine",
          "[codegen][facet][security]") {
  for (const auto engine :
       {validation_engine::std_regex, validation_engine::re2}) {
    CHECK_THROWS_AS(validate_body_for_pattern("[a-z-[aeiou]]", engine),
                    std::invalid_argument);
  }
}

// ===== Facet validation: complex type with simple content =====

TEST_CASE("complex type with simple content and min_inclusive facet",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_inclusive = "0";

  content_type ct(content_kind::simple,
                  simple_content{qname{xs_ns, "int"},
                                 derivation_method::restriction, facets});

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PriceType"}, false, false,
                   std::move(ct),
                   {attribute_use{qname{"", "currency"}, qname{xs_ns, "string"},
                                  true, std::nullopt, std::nullopt}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_price_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->return_type == "bool");
  CHECK(fn->parameters.find("const price_type&") != std::string::npos);
  CHECK(fn->body.find("value.value >= xb::parse<int32_t>(\"0\")") !=
        std::string::npos);
}

TEST_CASE("complex type with simple content facets AND assertions",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.max_inclusive = "100";

  content_type ct(content_kind::simple,
                  simple_content{qname{xs_ns, "int"},
                                 derivation_method::restriction, facets});

  s.add_complex_type(complex_type(
      qname{"http://example.com/test", "ScoreType"}, false, false,
      std::move(ct), {}, {}, std::nullopt, std::nullopt, {{"value >= 0"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_score_type");
  REQUIRE(fn != nullptr);
  // Both assertion and facet check should be present
  CHECK(fn->body.find("value.value >= 0") != std::string::npos);
  CHECK(fn->body.find("value.value <= xb::parse<int32_t>(\"100\")") !=
        std::string::npos);
  CHECK(fn->body.find("&&") != std::string::npos);
}

TEST_CASE("complex type without simple content: no facet checks",
          "[codegen][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "x"},
                                      qname{xs_ns, "string"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "PlainCt"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_plain_ct");
  CHECK(fn == nullptr);
}

// ===== Cardinality validation =====

TEST_CASE("complex type with minOccurs=2 maxOccurs=5 generates size checks",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{2, 5});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_list_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value.item.size() >= 2") != std::string::npos);
  CHECK(fn->body.find("value.item.size() <= 5") != std::string::npos);
}

TEST_CASE("complex type with minOccurs=1 maxOccurs=unbounded: only min check",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "entry"},
                                      qname{xs_ns, "int"}),
                         occurrence{1, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "NonEmptyList"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_non_empty_list");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value.entry.size() >= 1") != std::string::npos);
  // No max check for unbounded
  CHECK(fn->body.find("value.entry.size() <=") == std::string::npos);
}

TEST_CASE("complex type with minOccurs=0 maxOccurs=3: only max check",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "tag"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, 3});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "TaggedType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_tagged_type");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("value.tag.size() <= 3") != std::string::npos);
  // No min check for 0
  CHECK(fn->body.find("value.tag.size() >=") == std::string::npos);
}

TEST_CASE("complex type with default cardinality (1,1): no validate function",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "x"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "DefaultCard"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_default_card");
  CHECK(fn == nullptr);
}

TEST_CASE("complex type with minOccurs=0 maxOccurs=unbounded: no validate",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "FreeList"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_free_list");
  CHECK(fn == nullptr);
}

TEST_CASE("cardinality checks combined with assertions",
          "[codegen][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "value"},
                                      qname{xs_ns, "int"}),
                         occurrence{1, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(
      qname{"http://example.com/test", "CheckedList"}, false, false,
      std::move(ct), {}, {}, std::nullopt, std::nullopt, {{"value >= 0"}}));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "validate_checked_list");
  REQUIRE(fn != nullptr);
  // Both assertion and cardinality check
  CHECK(fn->body.find("value.value >= 0") != std::string::npos);
  CHECK(fn->body.find("value.value.size() >= 1") != std::string::npos);
  CHECK(fn->body.find("&&") != std::string::npos);
}

// ===== Validation mode configuration =====

TEST_CASE("validation_mode::none suppresses validate functions",
          "[codegen][validation_mode]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Type with assertion — would normally generate a validate function
  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "x"}, qname{xs_ns, "int"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Checked"},
                                  false, false, std::move(ct), {}, {},
                                  std::nullopt, std::nullopt, {{"x > 0"}}));

  // Type with facets — would also normally generate validate
  facet_set facets;
  facets.min_inclusive = "0";
  s.add_simple_type(simple_type(qname{"http://example.com/test", "NonNeg"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.validation = validation_mode::none;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  CHECK(find_function(files[0], "validate_checked") == nullptr);
  CHECK(find_function(files[0], "validate_non_neg") == nullptr);
}

TEST_CASE("validation_mode::on_demand generates validate functions (default)",
          "[codegen][validation_mode]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.min_inclusive = "0";
  s.add_simple_type(simple_type(qname{"http://example.com/test", "NonNeg"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "integer"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  // Default options (on_demand is default)
  codegen gen(ss, types);
  auto files = gen.generate();

  CHECK(find_function(files[0], "validate_non_neg") != nullptr);
}

// ===== Enum value deduplication =====

TEST_CASE("enum values with case-only difference are disambiguated",
          "[codegen][enum]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Enum with both uppercase and lowercase single-char values
  // (like FIXML's ExecInst_enum_t which has A-Z and a-z)
  facet_set facets;
  facets.enumeration = {"A", "B", "a", "b"};
  s.add_simple_type(simple_type(qname{"urn:test", "Side_t"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(!files.empty());
  auto* e = find_enum(files[0], "side_t");
  REQUIRE(e != nullptr);
  REQUIRE(e->values.size() == 4);

  // All four enum values must have unique C++ identifiers
  std::set<std::string> identifiers;
  for (const auto& v : e->values)
    identifiers.insert(v.name);
  CHECK(identifiers.size() == 4);

  // The original string values must be preserved for serialization
  std::set<std::string> originals;
  for (const auto& v : e->values)
    originals.insert(v.xml_value);
  CHECK(originals.count("A") == 1);
  CHECK(originals.count("B") == 1);
  CHECK(originals.count("a") == 1);
  CHECK(originals.count("b") == 1);
}

// ===== URN namespace stem extraction =====
// stem_for_namespace must produce valid filenames from URN-style namespaces
// (colon-separated), not just URL-style (slash-separated).

TEST_CASE("URN namespace produces valid filename stem", "[codegen]") {
  schema s;
  std::string urn = "urn:oasis:names:specification:ubl:schema:xsd:Invoice-2";
  s.set_target_namespace(urn);

  // Need at least one type so codegen emits a file
  facet_set facets;
  facets.enumeration = {"A", "B"};
  s.add_simple_type(simple_type(qname{urn, "StatusCode"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.namespace_map[urn] = "ubl::invoice";
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  REQUIRE(!files.empty());
  // The filename stem should be derived from the last segment after ':'
  // i.e. "Invoice-2" -> "invoice_2.hpp", NOT the full URN
  for (const auto& f : files) {
    CHECK(f.filename.find(':') == std::string::npos);
    CHECK(f.filename == "invoice_2.hpp");
  }
}

TEST_CASE("URL namespace still produces valid filename stem", "[codegen]") {
  schema s;
  std::string url = "http://example.com/order";
  s.set_target_namespace(url);

  facet_set facets;
  facets.enumeration = {"X", "Y"};
  s.add_simple_type(simple_type(qname{url, "OrderCode"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(!files.empty());
  for (const auto& f : files) {
    CHECK(f.filename == "order.hpp");
  }
}

TEST_CASE("fragment URI namespace produces valid filename stem", "[codegen]") {
  schema s;
  std::string uri = "http://uri.etsi.org/01903/v1.3.2#";
  s.set_target_namespace(uri);

  facet_set facets;
  facets.enumeration = {"P", "Q"};
  s.add_simple_type(simple_type(qname{uri, "HashCode"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.namespace_map[uri] = "etsi::xades132";
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  REQUIRE(!files.empty());
  for (const auto& f : files) {
    CHECK(f.filename.find('#') == std::string::npos);
    // "v1.3.2#" -> strip '#' -> "v1.3.2" -> to_snake_case -> "v1_3_2"
    CHECK(f.filename == "v1_3_2.hpp");
  }
}

TEST_CASE("cross-namespace include uses URN stem for filename", "[codegen]") {
  // Schema A in a URN namespace, Schema B references types from A
  std::string urn_a =
      "urn:oasis:names:specification:ubl:schema:xsd:CommonBasicComponents-2";
  std::string urn_b = "urn:oasis:names:specification:ubl:schema:xsd:Invoice-2";

  schema sa;
  sa.set_target_namespace(urn_a);
  sa.add_simple_type(simple_type(qname{urn_a, "IDType"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "string"}));

  schema sb;
  sb.set_target_namespace(urn_b);
  // Complex type referencing a type from urn_a
  model_group seq(compositor_kind::sequence);
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{urn_b, "ID"}, qname{urn_a, "IDType"}));
  seq = model_group(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));
  sb.add_complex_type(
      complex_type(qname{urn_b, "InvoiceType"}, false, false, std::move(ct)));

  schema_set ss;
  ss.add(std::move(sa));
  ss.add(std::move(sb));
  ss.resolve();

  codegen_options opts;
  opts.namespace_map[urn_a] = "ubl::cbc";
  opts.namespace_map[urn_b] = "ubl::invoice";
  auto types = default_types();
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Find the Invoice file — it should include the CBC header
  const cpp_file* invoice_file = nullptr;
  for (const auto& f : files) {
    if (f.filename == "invoice_2.hpp") {
      invoice_file = &f;
      break;
    }
  }
  REQUIRE(invoice_file != nullptr);

  // The include path should use the URN stem, not the full URN
  bool has_cbc_include = false;
  for (const auto& inc : invoice_file->includes) {
    CHECK(inc.path.find(':') == std::string::npos);
    if (inc.path.find("common_basic_components_2") != std::string::npos)
      has_cbc_include = true;
  }
  CHECK(has_cbc_include);
}

// -- interleave compositor (RELAX NG support) ---------------------------------

TEST_CASE("interleave compositor generates struct fields like sequence",
          "[codegen]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Complex type with interleave compositor (unordered group)
  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"urn:test", "alpha"}, qname{xs_ns, "string"}));
  particles.emplace_back(
      element_decl(qname{"urn:test", "beta"}, qname{xs_ns, "int"}));
  model_group mg(compositor_kind::interleave, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(mg)));

  s.add_complex_type(complex_type(qname{"urn:test", "UnorderedType"}, false,
                                  false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* st = find_struct(files[0], "unordered_type");
  REQUIRE(st != nullptr);

  // Interleave should produce individual fields (not a variant)
  auto* f_alpha = find_field(*st, "alpha");
  auto* f_beta = find_field(*st, "beta");
  REQUIRE(f_alpha != nullptr);
  REQUIRE(f_beta != nullptr);
  CHECK(f_alpha->type == "std::string");
  CHECK(f_beta->type == "int32_t");
}

// Field name that shadows a type name in the same namespace gets
// disambiguated with a trailing underscore (mirrors keyword escaping).
TEST_CASE("field name shadowing type name is disambiguated", "[codegen]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Type "part" — a simple struct
  {
    std::vector<particle> particles;
    particles.emplace_back(
        element_decl(qname{"urn:test", "title"}, qname{xs_ns, "string"}));
    model_group seq(compositor_kind::sequence, std::move(particles));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));
    s.add_complex_type(
        complex_type(qname{"urn:test", "Part"}, false, false, std::move(ct)));
  }

  // Type "book" — has a field named "part" which collides with type "part"
  {
    std::vector<particle> particles;
    particles.emplace_back(
        element_decl(qname{"urn:test", "part"}, qname{"urn:test", "Part"}),
        occurrence{1, unbounded});
    model_group seq(compositor_kind::sequence, std::move(particles));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));
    s.add_complex_type(
        complex_type(qname{"urn:test", "Book"}, false, false, std::move(ct)));
  }

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* book = find_struct(files[0], "book");
  REQUIRE(book != nullptr);

  // The field should be renamed to "part_" to avoid shadowing the type "part"
  auto* f = find_field(*book, "part_");
  REQUIRE(f != nullptr);
  CHECK(f->type == "std::vector<part>");

  // Original name "part" should NOT exist as a field
  CHECK(find_field(*book, "part") == nullptr);
}

// ===== Attribute field name disambiguation in write/read =====

TEST_CASE("attribute field name disambiguated in write function",
          "[codegen][serialization]") {
  // When an attribute name shadows a type name, the field gets a '_' suffix.
  // The write/read functions must use the same disambiguated name.
  schema s;
  s.set_target_namespace("urn:test");

  // Type "revision" exists in the schema
  {
    content_type ct;
    s.add_complex_type(complex_type(qname{"urn:test", "Revision"}, false, false,
                                    std::move(ct)));
  }

  // Type "item" has an attribute named "revision" which shadows type "revision"
  {
    std::vector<attribute_use> attrs;
    attrs.push_back(attribute_use{qname{"", "revision"}, qname{xs_ns, "string"},
                                  false, std::nullopt, std::nullopt});
    content_type ct;
    s.add_complex_type(complex_type(qname{"urn:test", "Item"}, false, false,
                                    std::move(ct), std::move(attrs)));
  }

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // Struct should have "revision_" (disambiguated)
  auto* st = find_struct(files[0], "item");
  REQUIRE(st != nullptr);
  CHECK(find_field(*st, "revision_") != nullptr);
  CHECK(find_field(*st, "revision") == nullptr);

  // Write function must reference "revision_" not "revision"
  auto* wfn = find_function(files[0], "write_item");
  REQUIRE(wfn != nullptr);
  CHECK(wfn->body.find("value.revision_") != std::string::npos);
  CHECK(wfn->body.find("value.revision)") == std::string::npos);

  // Read function must reference "revision_" not "revision"
  auto* rfn = find_function(files[0], "read_item");
  REQUIRE(rfn != nullptr);
  CHECK(rfn->body.find("result.revision_") != std::string::npos);
  CHECK(rfn->body.find("result.revision)") == std::string::npos);
  CHECK(rfn->body.find("result.revision =") == std::string::npos);
}

TEST_CASE(
    "element-attribute name collision: attribute field gets extra underscore",
    "[codegen][serialization]") {
  // When an element particle and an attribute share the same XML local name,
  // the element field occupies the first disambiguated name (e.g. "revision_")
  // and the attribute field must get an additional underscore ("revision__").
  // Write/read functions must use the correct field name for each.
  schema s;
  s.set_target_namespace("urn:test");

  // Type "revision" (complex, so "revision" is a known type name)
  {
    content_type ct;
    s.add_complex_type(complex_type(qname{"urn:test", "revision"}, false, false,
                                    std::move(ct)));
  }

  // Type "container" with:
  //   - element particle "revision" (type revision, unbounded)
  //   - attribute "revision" (type string, optional)
  {
    std::vector<particle> particles;
    particles.emplace_back(element_decl(qname{"urn:test", "revision"},
                                        qname{"urn:test", "revision"}),
                           occurrence{0, unbounded});
    model_group seq(compositor_kind::sequence, std::move(particles));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));

    std::vector<attribute_use> attrs;
    attrs.push_back(attribute_use{qname{"", "revision"}, qname{xs_ns, "string"},
                                  false, std::nullopt, std::nullopt});

    s.add_complex_type(complex_type(qname{"urn:test", "container"}, false,
                                    false, std::move(ct), std::move(attrs)));
  }

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // Struct: element field "revision_", attribute field "revision__"
  auto* st = find_struct(files[0], "container");
  REQUIRE(st != nullptr);
  CHECK(find_field(*st, "revision_") != nullptr);  // element
  CHECK(find_field(*st, "revision__") != nullptr); // attribute

  // Write function must use "revision__" for the attribute, not "revision_"
  auto* wfn = find_function(files[0], "write_container");
  REQUIRE(wfn != nullptr);
  CHECK(wfn->body.find("value.revision__") != std::string::npos);

  // Read function must use "revision__" for the attribute
  auto* rfn = find_function(files[0], "read_container");
  REQUIRE(rfn != nullptr);
  CHECK(rfn->body.find("result.revision__") != std::string::npos);
}

// ===== Mixed Content Codegen: Write and Read =====

TEST_CASE("mixed content write function dispatches element alternatives",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "bold"},
                                      qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "italic"}, qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::mixed,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MixedType"},
                                  false, true, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* fn = find_function(files[0], "write_mixed_type");
  REQUIRE(fn != nullptr);
  // Write function should handle string text nodes
  CHECK(fn->body.find("writer.characters(v)") != std::string::npos);
  // Write function should handle element alternatives (bold, italic)
  CHECK(fn->body.find("writer.start_element") != std::string::npos);
  CHECK(fn->body.find("writer.end_element") != std::string::npos);
}

TEST_CASE("mixed content read function handles text and element nodes",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "bold"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::mixed,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "MixedType"},
                                  false, true, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* fn = find_function(files[0], "read_mixed_type");
  REQUIRE(fn != nullptr);
  // Read function should handle characters (text) nodes
  CHECK(fn->body.find("characters") != std::string::npos);
  // Read function should handle element dispatching
  CHECK(fn->body.find("start_element") != std::string::npos);
}

namespace {

  // A type whose content model is a top choice of two elements.  When
  // `repeat` is true, the compositor is the only particle of a sequence,
  // with the occurrence 0 to unbounded: this is how the schema parser keeps
  // the occurrence of a top compositor.
  schema
  schema_with_top_choice(bool mixed, bool repeat) {
    schema s;
    s.set_target_namespace("http://example.com/test");

    std::vector<particle> particles;
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "bold"}, qname{xs_ns, "string"}));
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "count"}, qname{xs_ns, "int"}));
    model_group choice(compositor_kind::choice, std::move(particles));

    std::optional<model_group> top;
    if (repeat) {
      model_group wrapper(compositor_kind::sequence);
      wrapper.add_particle(
          particle(std::make_unique<model_group>(std::move(choice)),
                   occurrence{0, unbounded}));
      top = std::move(wrapper);
    } else {
      top = std::move(choice);
    }
    content_type ct(mixed ? content_kind::mixed : content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(top)));
    s.add_complex_type(complex_type(qname{"http://example.com/test", "T"},
                                    false, mixed, std::move(ct)));
    return s;
  }

  cpp_file
  generate_one(schema s) {
    auto ss = make_schema_set(std::move(s));
    auto types = default_types();
    codegen gen(ss, types);
    auto files = gen.generate();
    return std::move(files.at(0));
  }

} // namespace

// Mixed content is a list of items already.  A repeating top compositor
// generates the same code as the compositor without the occurrence.
TEST_CASE("mixed content with a repeating top choice keeps its elements",
          "[codegen][mixed]") {
  const auto plain = generate_one(schema_with_top_choice(true, false));
  const auto repeated = generate_one(schema_with_top_choice(true, true));

  auto* plain_struct = find_struct(plain, "t");
  auto* repeated_struct = find_struct(repeated, "t");
  REQUIRE(plain_struct != nullptr);
  REQUIRE(repeated_struct != nullptr);
  auto* plain_field = find_field(*plain_struct, "content");
  auto* repeated_field = find_field(*repeated_struct, "content");
  REQUIRE(plain_field != nullptr);
  REQUIRE(repeated_field != nullptr);
  CHECK(repeated_field->type == plain_field->type);
  // The variant has the type of each element, not only std::string.
  CHECK(repeated_field->type != "std::vector<std::variant<std::string>>");

  for (const std::string name : {"read_t", "write_t"}) {
    CAPTURE(name);
    auto* plain_fn = find_function(plain, name);
    auto* repeated_fn = find_function(repeated, name);
    REQUIRE(plain_fn != nullptr);
    REQUIRE(repeated_fn != nullptr);
    CHECK(repeated_fn->body == plain_fn->body);
  }
}

// In element-only content the occurrence of the top compositor decides the
// type of the field.
TEST_CASE("element content with a repeating top choice has a vector field",
          "[codegen][occurrence]") {
  const auto plain = generate_one(schema_with_top_choice(false, false));
  const auto repeated = generate_one(schema_with_top_choice(false, true));

  auto* plain_struct = find_struct(plain, "t");
  auto* repeated_struct = find_struct(repeated, "t");
  REQUIRE(plain_struct != nullptr);
  REQUIRE(repeated_struct != nullptr);
  auto* plain_field = find_field(*plain_struct, "choice");
  auto* repeated_field = find_field(*repeated_struct, "choice");
  REQUIRE(plain_field != nullptr);
  REQUIRE(repeated_field != nullptr);
  CHECK(plain_field->type.find("std::vector") == std::string::npos);
  CHECK(repeated_field->type.find("std::vector") != std::string::npos);
}

namespace {

  // The same as schema_with_top_choice for any kind of compositor, with an
  // optional wildcard as a third particle.
  schema
  schema_with_top_group(compositor_kind kind, bool mixed, bool repeat,
                        bool with_wildcard) {
    schema s;
    s.set_target_namespace("http://example.com/test");

    std::vector<particle> particles;
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "bold"}, qname{xs_ns, "string"}));
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "count"}, qname{xs_ns, "int"}));
    if (with_wildcard) { particles.emplace_back(wildcard{}, occurrence{}); }
    model_group group(kind, std::move(particles));

    std::optional<model_group> top;
    if (repeat) {
      model_group wrapper(compositor_kind::sequence);
      wrapper.add_particle(
          particle(std::make_unique<model_group>(std::move(group)),
                   occurrence{0, unbounded}));
      top = std::move(wrapper);
    } else {
      top = std::move(group);
    }
    content_type ct(mixed ? content_kind::mixed : content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(top)));
    s.add_complex_type(complex_type(qname{"http://example.com/test", "T"},
                                    false, mixed, std::move(ct)));
    return s;
  }

  std::string
  struct_fields(const cpp_file& file) {
    const auto* st = find_struct(file, "t");
    std::string text;
    if (st != nullptr) {
      for (const auto& f : st->fields) {
        text += f.type + " " + f.name + ";";
      }
    }
    return text;
  }

} // namespace

// Characterization: a repeating top sequence or all gives the same code as
// the plain compositor in mixed content, and a vector in element-only
// content.  The wildcard is a particle of the compositor in both.
TEST_CASE("a repeating top sequence or all in mixed content is the plain "
          "compositor",
          "[codegen][mixed][occurrence]") {
  for (const auto kind : {compositor_kind::sequence, compositor_kind::all}) {
    for (const bool wildcard : {false, true}) {
      CAPTURE(kind, wildcard);
      const auto plain =
          generate_one(schema_with_top_group(kind, true, false, wildcard));
      const auto repeated =
          generate_one(schema_with_top_group(kind, true, true, wildcard));
      CHECK(struct_fields(repeated) == struct_fields(plain));
      for (const std::string name : {"read_t", "write_t"}) {
        CAPTURE(name);
        auto* plain_fn = find_function(plain, name);
        auto* repeated_fn = find_function(repeated, name);
        REQUIRE(plain_fn != nullptr);
        REQUIRE(repeated_fn != nullptr);
        CHECK(repeated_fn->body == plain_fn->body);
      }
    }
  }
}

// The type has one field: the vector of the structs of one repetition.  The
// elements of the group are fields of that struct, not of the type.
TEST_CASE("a repeating top sequence or all in element content has a vector "
          "of repetitions",
          "[codegen][occurrence]") {
  for (const auto kind : {compositor_kind::sequence, compositor_kind::all}) {
    for (const bool wildcard : {false, true}) {
      CAPTURE(kind, wildcard);
      const auto plain =
          generate_one(schema_with_top_group(kind, false, false, wildcard));
      const auto repeated =
          generate_one(schema_with_top_group(kind, false, true, wildcard));
      // The elements of a wildcard are a vector in the plain compositor too.
      CHECK((wildcard ||
             struct_fields(plain).find("std::vector<") == std::string::npos));
      CHECK(struct_fields(repeated) == "std::vector<t_group> group;");
      CHECK(struct_fields(repeated) != struct_fields(plain));
    }
  }
}

namespace {

  const std::string rg_ns = "http://example.com/test";

  particle
  rg_element(const std::string& name, const std::string& type,
             occurrence occurs = {}) {
    return particle(element_decl(qname{rg_ns, name}, qname{xs_ns, type}),
                    occurs);
  }

  particle
  rg_group(compositor_kind kind, std::vector<particle> members,
           occurrence occurs) {
    return particle(std::make_unique<model_group>(kind, std::move(members)),
                    occurs);
  }

  template <typename... Particles>
  std::vector<particle>
  rg_list(Particles... particles) {
    std::vector<particle> list;
    (list.push_back(std::move(particles)), ...);
    return list;
  }

  // A schema with the type T.  The top compositor of T is a sequence of
  // `top`.
  schema
  rg_schema(std::vector<particle> top) {
    schema s;
    s.set_target_namespace(rg_ns);
    model_group seq(compositor_kind::sequence, std::move(top));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));
    s.add_complex_type(
        complex_type(qname{rg_ns, "T"}, false, false, std::move(ct)));
    return s;
  }

  // The group (a, b?) of the examples.
  std::vector<particle>
  rg_a_b_optional() {
    return rg_list(rg_element("a", "string"),
                   rg_element("b", "int", occurrence{0, 1}));
  }

  int
  rg_declaration_index(const cpp_file& file, const std::string& name) {
    int index = 0;
    for (const auto& decl : file.namespaces.at(0).declarations) {
      if (auto* st = std::get_if<cpp_struct>(&decl)) {
        if (st->name == name) return index;
      }
      ++index;
    }
    return -1;
  }

  // The names and types of the fields of a struct, as "type name;" items.
  std::string
  rg_fields(const cpp_file& file, const std::string& struct_name) {
    const auto* st = find_struct(file, struct_name);
    std::string text;
    if (st != nullptr) {
      for (const auto& f : st->fields) {
        text += f.type + " " + f.name + ";";
      }
    }
    return text;
  }

} // namespace

TEST_CASE("a repeated top sequence is a vector of one struct per repetition",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(
      rg_schema(rg_list(rg_group(compositor_kind::sequence, rg_a_b_optional(),
                                 occurrence{0, unbounded}))));

  const auto* item = find_struct(file, "t_group");
  REQUIRE(item != nullptr);
  CHECK(item->generate_equality);
  CHECK(rg_fields(file, "t_group") ==
        "std::string a;std::optional<int32_t> b;");
  CHECK(rg_fields(file, "t") == "std::vector<t_group> group;");
  // The struct of a repetition comes before the type that holds it.
  CHECK(rg_declaration_index(file, "t_group") >= 0);
  CHECK(rg_declaration_index(file, "t_group") <
        rg_declaration_index(file, "t"));
}

TEST_CASE("a repeated top all keeps the cardinality of each element in the "
          "struct of a repetition",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(rg_schema(
      rg_list(rg_group(compositor_kind::all,
                       rg_list(rg_element("a", "string"),
                               rg_element("c", "int", occurrence{0, unbounded}),
                               particle(wildcard{}, occurrence{})),
                       occurrence{1, 3}))));

  CHECK(rg_fields(file, "t_group") == "std::string a;std::vector<int32_t> c;"
                                      "std::vector<xb::any_element> any;");
  CHECK(rg_fields(file, "t") == "std::vector<t_group> group;");
}

TEST_CASE("a type with two repeated groups numbers the structs and the fields",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(rg_schema(rg_list(
      rg_group(compositor_kind::sequence, rg_list(rg_element("x", "string")),
               occurrence{0, unbounded}),
      rg_group(compositor_kind::all, rg_list(rg_element("y", "int")),
               occurrence{1, unbounded}))));

  CHECK(rg_fields(file, "t_group") == "std::string x;");
  CHECK(rg_fields(file, "t_group_2") == "int32_t y;");
  CHECK(rg_fields(file, "t") ==
        "std::vector<t_group> group;std::vector<t_group_2> group_2;");
}

TEST_CASE("a repeated sequence inside a sequence is a vector of repetitions",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(
      rg_schema(rg_list(rg_element("head", "string"),
                        rg_group(compositor_kind::sequence, rg_a_b_optional(),
                                 occurrence{1, unbounded}),
                        rg_element("tail", "int", occurrence{0, 1}))));

  CHECK(rg_fields(file, "t_group") ==
        "std::string a;std::optional<int32_t> b;");
  CHECK(rg_fields(file, "t") == "std::string head;std::vector<t_group> group;"
                                "std::optional<int32_t> tail;");
}

// The type group exists in the schema for schemas.  A field named like a type
// gets an underscore, and the reader and the writer use the same name.
TEST_CASE("the field of a repeated group does not take the name of a type",
          "[codegen][occurrence][group]") {
  auto s = rg_schema(rg_list(rg_group(
      compositor_kind::sequence, rg_a_b_optional(), occurrence{0, unbounded})));
  s.add_complex_type(
      complex_type(qname{rg_ns, "group"}, false, false, content_type{}));
  const auto file = generate_one(std::move(s));

  CHECK(rg_fields(file, "t") == "std::vector<t_group_> group_;");
  const auto* write = find_function(file, "write_t");
  REQUIRE(write != nullptr);
  CHECK(write->body.find("value.group_") != std::string::npos);
  const auto* read = find_function(file, "read_t");
  REQUIRE(read != nullptr);
  CHECK(read->body.find("result.group_.") != std::string::npos);
  CHECK(read->body.find("result.group.") == std::string::npos);
}

// A choice with no element makes no field.  It is not a member of the
// repetition struct, and it does not take the number of a choice.
TEST_CASE("an empty choice in a repeated sequence is not a member of the "
          "repetition struct",
          "[codegen][occurrence][group]") {
  {
    const auto file = generate_one(rg_schema(rg_list(
        rg_group(compositor_kind::sequence,
                 rg_list(rg_group(compositor_kind::choice,
                                  std::vector<particle>{}, occurrence{}),
                         rg_element("a", "string")),
                 occurrence{0, unbounded}))));
    CHECK(rg_fields(file, "t_group") == "std::string a;");
    const auto* write = find_function(file, "write_t");
    REQUIRE(write != nullptr);
    CHECK(write->body.find("group_item.a") != std::string::npos);
  }
  {
    const auto file = generate_one(rg_schema(rg_list(rg_group(
        compositor_kind::sequence,
        rg_list(
            rg_group(compositor_kind::choice, std::vector<particle>{},
                     occurrence{}),
            rg_group(compositor_kind::choice,
                     rg_list(rg_element("c", "int"), rg_element("d", "string")),
                     occurrence{})),
        occurrence{0, unbounded}))));
    CHECK(rg_fields(file, "t_group") ==
          "std::variant<int32_t, std::string> choice;");
    const auto* write = find_function(file, "write_t");
    const auto* read = find_function(file, "read_t");
    REQUIRE(write != nullptr);
    REQUIRE(read != nullptr);
    CHECK(write->body.find("group_item.choice") != std::string::npos);
    CHECK(read->body.find("result.group.back().choice") != std::string::npos);
  }
}

// The name of the field of a group is the first one that the type does not
// use.
TEST_CASE("the field of a repeated group takes the next name that is free",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(rg_schema(
      rg_list(rg_element("group", "string"), rg_element("group_2", "int"),
              rg_group(compositor_kind::sequence, rg_a_b_optional(),
                       occurrence{0, unbounded}))));

  CHECK(rg_fields(file, "t") ==
        "std::string group;int32_t group_2;std::vector<t_group_3> group_3;");
  CHECK(rg_fields(file, "t_group_3") ==
        "std::string a;std::optional<int32_t> b;");
}

// The reader of an xs:all keeps one flag for each member.  The number of the
// members is known when the code is generated, so the flags do not allocate.
TEST_CASE("the reader of a repeated xs:all keeps the flags in a std::bitset",
          "[codegen][occurrence][group]") {
  const auto file = generate_one(rg_schema(rg_list(rg_group(
      compositor_kind::all, rg_a_b_optional(), occurrence{0, unbounded}))));
  const auto* read = find_function(file, "read_t");
  REQUIRE(read != nullptr);
  CHECK(read->body.find("std::bitset<2>") != std::string::npos);
  CHECK(read->body.find("std::vector<bool>") == std::string::npos);
}

TEST_CASE("a group reference with maxOccurs above one is a vector of "
          "repetitions",
          "[codegen][occurrence][group]") {
  auto s = rg_schema(
      rg_list(particle(group_ref{qname{rg_ns, "G"}}, occurrence{0, 4})));
  s.add_model_group_def(
      model_group_def(qname{rg_ns, "G"}, model_group(compositor_kind::sequence,
                                                     rg_a_b_optional())));
  const auto file = generate_one(std::move(s));

  CHECK(rg_fields(file, "t_group") ==
        "std::string a;std::optional<int32_t> b;");
  CHECK(rg_fields(file, "t") == "std::vector<t_group> group;");
}

namespace {

  // The content of a repeated sequence that a repetition struct does not
  // hold.  Each case gives the schema of the type T with that content.
  schema
  rg_unsupported_nested_sequence() {
    return rg_schema(rg_list(rg_group(
        compositor_kind::sequence,
        rg_list(rg_element("a", "string"),
                rg_group(compositor_kind::sequence,
                         rg_list(rg_element("c", "int")), occurrence{})),
        occurrence{0, unbounded})));
  }

  schema
  rg_unsupported_nested_group_reference() {
    auto s = rg_schema(rg_list(
        rg_group(compositor_kind::sequence,
                 rg_list(rg_element("a", "string"),
                         particle(group_ref{qname{rg_ns, "G"}}, occurrence{})),
                 occurrence{0, unbounded})));
    s.add_model_group_def(model_group_def(
        qname{rg_ns, "G"}, model_group(compositor_kind::sequence,
                                       rg_list(rg_element("c", "int")))));
    return s;
  }

  schema
  rg_unsupported_substitution_group() {
    auto s = rg_schema(rg_list(rg_group(
        compositor_kind::sequence,
        rg_list(rg_element("a", "string"),
                particle(element_ref{qname{rg_ns, "Shape"}}, occurrence{})),
        occurrence{0, unbounded})));
    s.add_element(element_decl(qname{rg_ns, "Shape"}, qname{xs_ns, "string"},
                               false, true));
    s.add_element(element_decl(qname{rg_ns, "Circle"}, qname{xs_ns, "string"},
                               false, false, {}, {}, qname{rg_ns, "Shape"}));
    return s;
  }

  schema
  rg_unsupported_conditional_type() {
    std::vector<type_alternative> alts = {
        {std::string("@k = '1'"), qname{rg_ns, "AType"}},
        {std::nullopt, qname{rg_ns, "BType"}},
    };
    auto s = rg_schema(rg_list(
        rg_group(compositor_kind::sequence,
                 rg_list(particle(
                     element_decl(qname{rg_ns, "item"}, qname{rg_ns, "BType"},
                                  false, false, std::nullopt, std::nullopt,
                                  std::nullopt, std::move(alts)),
                     occurrence{})),
                 occurrence{0, unbounded})));
    s.add_complex_type(
        complex_type(qname{rg_ns, "AType"}, false, false, content_type{}));
    s.add_complex_type(
        complex_type(qname{rg_ns, "BType"}, false, false, content_type{}));
    return s;
  }

} // namespace

// A repeated group with such a member is not a vector of repetitions.  The
// generator gives the code that it gave before the repetition structs: the
// members are fields of the type, and each of them is a vector.
TEST_CASE("a repeated group with a nested sequence, a group reference to a "
          "sequence, a substitution group or a conditional type still "
          "generates, with the members as vectors of the type",
          "[codegen][occurrence][group]") {
  const auto nested_sequence = generate_one(rg_unsupported_nested_sequence());
  CHECK(rg_fields(nested_sequence, "t") ==
        "std::vector<std::string> a;std::vector<int32_t> c;");
  CHECK(find_struct(nested_sequence, "t_group") == nullptr);

  const auto group_reference =
      generate_one(rg_unsupported_nested_group_reference());
  CHECK(rg_fields(group_reference, "t") ==
        "std::vector<std::string> a;std::vector<int32_t> c;");

  const auto substitution = generate_one(rg_unsupported_substitution_group());
  CHECK(rg_fields(substitution, "t") ==
        "std::vector<std::string> a;"
        "std::vector<std::variant<std::string>> shape;");

  const auto conditional = generate_one(rg_unsupported_conditional_type());
  CHECK(rg_fields(conditional, "t") ==
        "std::vector<std::variant<a_type, b_type>> item;");
}

namespace {

  // The group (a, (c | d)) of the type T, repeated.
  schema
  rg_choice_member(occurrence choice_occurs) {
    return rg_schema(
        rg_list(rg_group(compositor_kind::sequence,
                         rg_list(rg_element("a", "string"),
                                 rg_group(compositor_kind::choice,
                                          rg_list(rg_element("c", "int"),
                                                  rg_element("d", "string")),
                                          choice_occurs)),
                         occurrence{0, unbounded})));
  }

} // namespace

TEST_CASE("a choice in a repeated sequence is a variant field of the "
          "repetition struct, with the cardinality of the choice",
          "[codegen][occurrence][group]") {
  const auto required = generate_one(rg_choice_member(occurrence{}));
  CHECK(rg_fields(required, "t_group") ==
        "std::string a;std::variant<int32_t, std::string> choice;");
  CHECK(rg_fields(required, "t") == "std::vector<t_group> group;");

  const auto optional = generate_one(rg_choice_member(occurrence{0, 1}));
  CHECK(rg_fields(optional, "t_group") ==
        "std::string a;std::optional<std::variant<int32_t, std::string>> "
        "choice;");

  const auto repeated =
      generate_one(rg_choice_member(occurrence{0, unbounded}));
  CHECK(rg_fields(repeated, "t_group") ==
        "std::string a;std::vector<std::variant<int32_t, std::string>> "
        "choice;");
}

TEST_CASE("a group reference to a choice in a repeated sequence is a member "
          "of the repetition struct, and the choices are numbered",
          "[codegen][occurrence][group]") {
  auto s = rg_schema(rg_list(rg_group(
      compositor_kind::sequence,
      rg_list(
          particle(group_ref{qname{rg_ns, "G"}}, occurrence{}),
          rg_element("annotation", "string", occurrence{0, unbounded}),
          rg_group(compositor_kind::choice,
                   rg_list(rg_element("x", "int"), rg_element("y", "boolean")),
                   occurrence{})),
      occurrence{0, unbounded})));
  s.add_model_group_def(model_group_def(
      qname{rg_ns, "G"},
      model_group(compositor_kind::choice,
                  rg_list(rg_element("c", "int"), rg_element("d", "string")))));
  const auto file = generate_one(std::move(s));

  CHECK(rg_fields(file, "t_group") ==
        "std::variant<int32_t, std::string> choice;"
        "std::vector<std::string> annotation;"
        "std::variant<int32_t, bool> choice_2;");
  CHECK(rg_fields(file, "t") == "std::vector<t_group> group;");
}

TEST_CASE("custom file suffixes in split mode", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/suffix-test");

  model_group seq(compositor_kind::sequence);
  content_type ct_content(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/suffix-test", "ItemType"}, false,
                   false, std::move(ct_content)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  opts.header_suffix = ".h";
  opts.source_suffix = ".cc";

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  REQUIRE(files.size() >= 2);

  bool found_h = false, found_cc = false;
  for (const auto& f : files) {
    if (f.filename.ends_with(".h")) found_h = true;
    if (f.filename.ends_with(".cc")) found_cc = true;
    // Must NOT have default suffixes
    CHECK(!f.filename.ends_with(".hpp"));
    CHECK(!f.filename.ends_with(".cpp"));
  }
  CHECK(found_h);
  CHECK(found_cc);
}

TEST_CASE("custom file suffixes in file_per_type mode", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/suffix-test");

  model_group seq(compositor_kind::sequence);
  content_type ct_content(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));
  s.add_complex_type(
      complex_type(qname{"http://example.com/suffix-test", "WidgetType"}, false,
                   false, std::move(ct_content)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::file_per_type;
  opts.header_suffix = ".hxx";
  opts.source_suffix = ".cxx";

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  for (const auto& f : files) {
    if (f.kind == file_kind::header)
      CHECK(f.filename.ends_with(".hxx"));
    else
      CHECK(f.filename.ends_with(".cxx"));
  }
}

// --- Group 2: Naming Conventions in Codegen ---

TEST_CASE("pascal_case type names in codegen", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.naming.type_style = naming_style::pascal_case;
  opts.naming.field_style = naming_style::snake_case;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // Type name should be PascalCase
  auto* st = find_struct(files[0], "PersonType");
  REQUIRE(st != nullptr);
  // Field name should still be snake_case
  CHECK(st->fields[0].name == "name");
}

TEST_CASE("pascal_case read/write function names match type style",
          "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.naming.type_style = naming_style::pascal_case;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* read_fn = find_function(files[0], "read_PersonType");
  auto* write_fn = find_function(files[0], "write_PersonType");
  CHECK(read_fn != nullptr);
  CHECK(write_fn != nullptr);

  // Should NOT have snake_case versions
  CHECK(find_function(files[0], "read_person_type") == nullptr);
  CHECK(find_function(files[0], "write_person_type") == nullptr);
}

TEST_CASE("pascal_case read/write function bodies use pascal-cased calls",
          "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Create two complex types where one references the other
  std::vector<particle> inner_particles;
  inner_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "value"}, qname{xs_ns, "string"}));
  model_group inner_seq(compositor_kind::sequence, std::move(inner_particles));
  content_type inner_ct(content_kind::element_only,
                        complex_content(qname{}, derivation_method::restriction,
                                        std::move(inner_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "InnerType"},
                                  false, false, std::move(inner_ct)));

  std::vector<particle> outer_particles;
  outer_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "inner"},
                   qname{"http://example.com/test", "InnerType"}));
  model_group outer_seq(compositor_kind::sequence, std::move(outer_particles));
  content_type outer_ct(content_kind::element_only,
                        complex_content(qname{}, derivation_method::restriction,
                                        std::move(outer_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "OuterType"},
                                  false, false, std::move(outer_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.naming.type_style = naming_style::pascal_case;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // The read_OuterType function body should call read_InnerType, not
  // read_inner_type
  auto* fn = find_function(files[0], "read_OuterType");
  REQUIRE(fn != nullptr);
  CHECK(fn->body.find("read_InnerType") != std::string::npos);
  CHECK(fn->body.find("read_inner_type") == std::string::npos);

  auto* wfn = find_function(files[0], "write_OuterType");
  REQUIRE(wfn != nullptr);
  CHECK(wfn->body.find("write_InnerType") != std::string::npos);
  CHECK(wfn->body.find("write_inner_type") == std::string::npos);
}

TEST_CASE("camel_case field names in codegen", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "first_name"}, qname{xs_ns, "string"}));
  particles.emplace_back(element_decl(
      qname{"http://example.com/test", "last_name"}, qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "PersonType"}, false, false,
                   std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.naming.field_style = naming_style::camel_case;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* st = find_struct(files[0], "person_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 2);
  CHECK(st->fields[0].name == "firstName");
  CHECK(st->fields[1].name == "lastName");
}

TEST_CASE("upper_snake enum values in codegen", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  facet_set facets;
  facets.enumeration = {"red", "green", "blue"};
  s.add_simple_type(simple_type(qname{"http://example.com/test", "ColorType"},
                                simple_type_variety::atomic,
                                qname{xs_ns, "string"}, facets));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.naming.enum_style = naming_style::upper_snake;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* en = find_enum(files[0], "color_type");
  REQUIRE(en != nullptr);
  REQUIRE(en->values.size() == 3);
  CHECK(en->values[0].name == "RED");
  CHECK(en->values[1].name == "GREEN");
  CHECK(en->values[2].name == "BLUE");
}

// --- Group 3: Separate Forward Declaration File ---

// Helper to count forward declarations in a file
static int
count_forward_decls(const cpp_file& file) {
  int count = 0;
  for (const auto& ns : file.namespaces)
    for (const auto& decl : ns.declarations)
      if (std::holds_alternative<cpp_forward_decl>(decl)) ++count;
  return count;
}

// Helper to find a file by name suffix
static const cpp_file*
find_file_ending_with(const std::vector<cpp_file>& files,
                      const std::string& suffix) {
  for (const auto& f : files)
    if (f.filename.ends_with(suffix)) return &f;
  return nullptr;
}

TEST_CASE("separate_fwd_header in split mode", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Two types in a mutual cycle: A references B and B references A
  // Type A
  {
    std::vector<particle> particles;
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "name"}, qname{xs_ns, "string"}));
    particles.emplace_back(
        element_decl(qname{"http://example.com/test", "b_ref"},
                     qname{"http://example.com/test", "TypeB"}),
        occurrence{0, 1});
    model_group seq(compositor_kind::sequence, std::move(particles));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));
    s.add_complex_type(complex_type(qname{"http://example.com/test", "TypeA"},
                                    false, false, std::move(ct)));
  }
  // Type B
  {
    std::vector<particle> particles;
    particles.emplace_back(element_decl(
        qname{"http://example.com/test", "value"}, qname{xs_ns, "int"}));
    particles.emplace_back(
        element_decl(qname{"http://example.com/test", "a_ref"},
                     qname{"http://example.com/test", "TypeA"}),
        occurrence{0, 1});
    model_group seq(compositor_kind::sequence, std::move(particles));
    content_type ct(content_kind::element_only,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(seq)));
    s.add_complex_type(complex_type(qname{"http://example.com/test", "TypeB"},
                                    false, false, std::move(ct)));
  }

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  opts.separate_fwd_header = true;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Should have 3 files: _fwd.hpp, .hpp, .cpp
  auto* fwd_file = find_file_ending_with(files, "_fwd.hpp");
  REQUIRE(fwd_file != nullptr);
  CHECK(fwd_file->kind == file_kind::header);
  CHECK(count_forward_decls(*fwd_file) > 0);

  // Main header should NOT contain forward declarations
  auto* main_hdr = find_file_ending_with(files, "test.hpp");
  REQUIRE(main_hdr != nullptr);
  CHECK(count_forward_decls(*main_hdr) == 0);

  // Main header should include the fwd file
  bool includes_fwd = false;
  for (const auto& inc : main_hdr->includes)
    if (inc.path.find("_fwd") != std::string::npos) includes_fwd = true;
  CHECK(includes_fwd);
}

TEST_CASE("separate_fwd_header defaults to false", "[codegen]") {
  codegen_options opts;
  CHECK(opts.separate_fwd_header == false);
}

TEST_CASE("no fwd file when no forward decls needed", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Non-recursive type -> no forward declarations
  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Simple"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.mode = output_mode::split;
  opts.separate_fwd_header = true;

  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // No forward decls needed -> no fwd file
  auto* fwd_file = find_file_ending_with(files, "_fwd.hpp");
  CHECK(fwd_file == nullptr);
}

// --- Group 4: Documentation from Annotations ---

TEST_CASE("generate_docs populates doc_comment on struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  auto ctype = complex_type(qname{"http://example.com/test", "PersonType"},
                            false, false, std::move(ct));
  ctype.set_doc_annotation({"A person record."});
  s.add_complex_type(std::move(ctype));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.generate_docs = true;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* st = find_struct(files[0], "person_type");
  REQUIRE(st != nullptr);
  CHECK(st->doc_comment == "A person record.");
}

TEST_CASE("generate_docs disabled produces no doc_comment", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "name"},
                                      qname{xs_ns, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  auto ctype = complex_type(qname{"http://example.com/test", "PersonType"},
                            false, false, std::move(ct));
  ctype.set_doc_annotation({"A person record."});
  s.add_complex_type(std::move(ctype));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types); // generate_docs defaults to false
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* st = find_struct(files[0], "person_type");
  REQUIRE(st != nullptr);
  CHECK(st->doc_comment.empty());
}

// --- Group 5: Encapsulation ---

// Helper to find a class declaration in a cpp_file
static const cpp_class*
find_class(const cpp_file& file, const std::string& name) {
  for (const auto& ns : file.namespaces) {
    for (const auto& decl : ns.declarations) {
      if (auto* c = std::get_if<cpp_class>(&decl)) {
        if (c->name == name) return c;
      }
    }
  }
  return nullptr;
}

TEST_CASE("encapsulation_mode::wrapped generates cpp_class", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(content_kind::element_only,
                  complex_content(qname(), derivation_method::restriction,
                                  model_group(compositor_kind::sequence)));
  auto& mg = std::get<complex_content>(ct.detail).content_model.value();
  mg.add_particle(
      particle(element_decl(qname("http://example.com/test", "name"),
                            qname(xs_ns, "string")),
               {}));
  mg.add_particle(particle(element_decl(qname("http://example.com/test", "age"),
                                        qname(xs_ns, "int")),
                           {}));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Person"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.encapsulation = encapsulation_mode::wrapped;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // Should produce a cpp_class, not a raw cpp_struct
  auto* cls = find_class(files[0], "person");
  REQUIRE(cls != nullptr);
  CHECK(cls->raw_struct_name == "person_data");
  REQUIRE(cls->fields.size() == 2);
  CHECK(cls->fields[0].name == "name");
  CHECK(cls->fields[1].name == "age");
}

TEST_CASE("encapsulation_mode defaults to raw_struct", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(content_kind::element_only,
                  complex_content(qname(), derivation_method::restriction,
                                  model_group(compositor_kind::sequence)));
  auto& mg = std::get<complex_content>(ct.detail).content_model.value();
  mg.add_particle(
      particle(element_decl(qname("http://example.com/test", "name"),
                            qname(xs_ns, "string")),
               {}));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "Person"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types); // default options
  auto files = gen.generate();
  REQUIRE(!files.empty());

  // Should produce raw struct, not class
  auto* st = find_struct(files[0], "person");
  CHECK(st != nullptr);
  auto* cls = find_class(files[0], "person");
  CHECK(cls == nullptr);
}

TEST_CASE("wrapped class has doc_comment from annotation", "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  content_type ct(content_kind::element_only,
                  complex_content(qname(), derivation_method::restriction,
                                  model_group(compositor_kind::sequence)));
  auto& mg = std::get<complex_content>(ct.detail).content_model.value();
  mg.add_particle(
      particle(element_decl(qname("http://example.com/test", "value"),
                            qname(xs_ns, "string")),
               {}));

  auto ctype = complex_type(qname{"http://example.com/test", "Item"}, false,
                            false, std::move(ct));
  ctype.set_doc_annotation({"An item record."});
  s.add_complex_type(std::move(ctype));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen_options opts;
  opts.encapsulation = encapsulation_mode::wrapped;
  opts.generate_docs = true;

  codegen gen(ss, types, opts);
  auto files = gen.generate();
  REQUIRE(!files.empty());

  auto* cls = find_class(files[0], "item");
  REQUIRE(cls != nullptr);
  CHECK(cls->doc_comment == "An item record.");
}

// --- Group ref with cardinality ---

TEST_CASE("group ref choice with unbounded generates vector of variant",
          "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Define a choice group: (a: string | b: int)
  std::vector<particle> group_particles;
  group_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "a"}, qname{xs_ns, "string"}));
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "b"}, qname{xs_ns, "int"}));
  s.add_model_group_def(model_group_def(
      qname{"http://example.com/test", "ItemGroup"},
      model_group(compositor_kind::choice, std::move(group_particles))));

  // Complex type: sequence containing group ref with maxOccurs=unbounded
  std::vector<particle> particles;
  particles.emplace_back(
      group_ref{qname{"http://example.com/test", "ItemGroup"}},
      occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "container_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 1);
  // Should be a vector of the choice variant
  CHECK(st->fields[0].type.find("std::vector<std::variant<") !=
        std::string::npos);
  CHECK(st->fields[0].name == "choice");
}

TEST_CASE("wrapped mode write function uses iterators for vector fields",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  codegen_options opts;
  opts.encapsulation = encapsulation_mode::wrapped;

  auto types = default_types();
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "write_list_type");
  REQUIRE(fn != nullptr);
  // Should use iterator-based loop, not range-for over container ref
  CHECK(fn->body.find("item_begin()") != std::string::npos);
  CHECK(fn->body.find("item_end()") != std::string::npos);
  // Should NOT use value.item() (old container-ref style)
  CHECK(fn->body.find("value.item()") == std::string::npos);
}

TEST_CASE("wrapped mode read function builds raw struct for vector fields",
          "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/test", "item"},
                                      qname{xs_ns, "string"}),
                         occurrence{0, unbounded});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "ListType"},
                                  false, false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  codegen_options opts;
  opts.encapsulation = encapsulation_mode::wrapped;

  auto types = default_types();
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_list_type");
  REQUIRE(fn != nullptr);
  // Read function should build raw struct, then wrap
  CHECK(fn->body.find("list_type_data result") != std::string::npos);
  CHECK(fn->body.find("result.item.push_back(") != std::string::npos);
  CHECK(fn->body.find("return list_type(std::move(result))") !=
        std::string::npos);
}

TEST_CASE("group ref choice with optional generates optional variant",
          "[codegen]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<particle> group_particles;
  group_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "x"}, qname{xs_ns, "string"}));
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "y"}, qname{xs_ns, "int"}));
  s.add_model_group_def(model_group_def(
      qname{"http://example.com/test", "OptGroup"},
      model_group(compositor_kind::choice, std::move(group_particles))));

  std::vector<particle> particles;
  particles.emplace_back(
      group_ref{qname{"http://example.com/test", "OptGroup"}},
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "OptContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);
  auto* st = find_struct(files[0], "opt_container_type");
  REQUIRE(st != nullptr);
  REQUIRE(st->fields.size() == 1);
  CHECK(st->fields[0].type.find("std::optional<std::variant<") !=
        std::string::npos);
  CHECK(st->fields[0].name == "choice");
}

TEST_CASE(
    "group ref choice read function assigns to variant field (non-repeating)",
    "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Define a choice group: (a: string | b: int)
  std::vector<particle> group_particles;
  group_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "a"}, qname{xs_ns, "string"}));
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "b"}, qname{xs_ns, "int"}));
  s.add_model_group_def(model_group_def(
      qname{"http://example.com/test", "ItemGroup"},
      model_group(compositor_kind::choice, std::move(group_particles))));

  // Complex type: sequence containing group ref with maxOccurs=1 (required)
  std::vector<particle> particles;
  particles.emplace_back(
      group_ref{qname{"http://example.com/test", "ItemGroup"}},
      occurrence{1, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  // Read function must assign to the variant field, not to individual element
  // fields (which don't exist as separate struct members)
  CHECK(fn->body.find("result.choice =") != std::string::npos);
  // Must NOT generate field-access like result.a or result.b
  CHECK(fn->body.find("result.a") == std::string::npos);
  CHECK(fn->body.find("result.b") == std::string::npos);
}

TEST_CASE(
    "group ref choice read function assigns to optional variant (optional)",
    "[codegen][serialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  // Define a choice group: (x: string | y: int)
  std::vector<particle> group_particles;
  group_particles.emplace_back(element_decl(
      qname{"http://example.com/test", "x"}, qname{xs_ns, "string"}));
  group_particles.emplace_back(
      element_decl(qname{"http://example.com/test", "y"}, qname{xs_ns, "int"}));
  s.add_model_group_def(model_group_def(
      qname{"http://example.com/test", "OptGroup"},
      model_group(compositor_kind::choice, std::move(group_particles))));

  // Complex type: sequence containing group ref with minOccurs=0, maxOccurs=1
  std::vector<particle> particles;
  particles.emplace_back(
      group_ref{qname{"http://example.com/test", "OptGroup"}},
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "OptContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  auto* fn = find_function(files[0], "read_opt_container_type");
  REQUIRE(fn != nullptr);
  // Read function must assign to the variant field
  CHECK(fn->body.find("result.choice =") != std::string::npos);
  // Must NOT generate field-access like result.x or result.y
  CHECK(fn->body.find("result.x") == std::string::npos);
  CHECK(fn->body.find("result.y") == std::string::npos);
}

// Cross-namespace from_string must be qualified
// ADL cannot find from_string across namespaces because the argument is
// std::string_view, which lives in std::, not the enum's namespace.
TEST_CASE("cross-namespace enum attribute qualifies from_string",
          "[codegen][deserialization]") {
  // Schema 1: defines an enum type in namespace "types"
  schema s1;
  s1.set_target_namespace("http://example.com/types");

  facet_set facets;
  facets.enumeration = {"Buy", "Sell"};
  s1.add_simple_type(simple_type(qname{"http://example.com/types", "SideType"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "string"}, facets));

  // Schema 2: defines a complex type in namespace "order" that uses the enum
  schema s2;
  s2.set_target_namespace("http://example.com/order");
  s2.add_import(schema_import{"http://example.com/types", ""});

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/types", "SideType"},
                   true,
                   {},
                   {}});

  s2.add_complex_type(
      complex_type(qname{"http://example.com/order", "OrderType"}, false, false,
                   std::move(ct), std::move(attrs)));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  // Find the read function for the order type (in schema 2's file)
  const cpp_function* fn = nullptr;
  for (const auto& f : files) {
    if (auto* found = find_function(f, "read_order_type")) {
      fn = found;
      break;
    }
  }
  REQUIRE(fn != nullptr);
  // The from_string call must be namespace-qualified since SideType is in
  // a different namespace than OrderType
  CHECK(fn->body.find("::side_type_from_string(") != std::string::npos);
}

// Cross-namespace to_string must be qualified for clarity, even though
// ADL would find it via the enum argument type.
TEST_CASE("cross-namespace enum attribute qualifies to_string in write",
          "[codegen][serialization]") {
  // Schema 1: defines an enum type in namespace "types"
  schema s1;
  s1.set_target_namespace("http://example.com/types");

  facet_set facets;
  facets.enumeration = {"Buy", "Sell"};
  s1.add_simple_type(simple_type(qname{"http://example.com/types", "SideType"},
                                 simple_type_variety::atomic,
                                 qname{xs_ns, "string"}, facets));

  // Schema 2: complex type with an enum attribute from schema 1
  schema s2;
  s2.set_target_namespace("http://example.com/order");
  s2.add_import(schema_import{"http://example.com/types", ""});

  content_type ct;
  ct.kind = content_kind::empty;

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/types", "SideType"},
                   true,
                   {},
                   {}});

  s2.add_complex_type(
      complex_type(qname{"http://example.com/order", "OrderType"}, false, false,
                   std::move(ct), std::move(attrs)));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  // Find the write function for the order type
  const cpp_function* fn = nullptr;
  for (const auto& f : files) {
    if (auto* found = find_function(f, "write_order_type")) {
      fn = found;
      break;
    }
  }
  REQUIRE(fn != nullptr);
  // The to_string call must be namespace-qualified
  CHECK(fn->body.find("::to_string(") != std::string::npos);
}

// ===== void field elimination =====

// Prohibited attributes (use="prohibited") should be omitted from the
// generated struct, not emitted as void fields.
TEST_CASE("codegen: prohibited attributes are omitted",
          "[codegen][void-fields]") {
  // Base type with an attribute
  schema s;
  s.set_target_namespace("urn:test");

  // Base complex type with a "ref" attribute
  std::vector<attribute_use> base_attrs;
  base_attrs.push_back(
      attribute_use{qname("", "ref"), qname(xs_ns, "QName"), false, {}, {}});
  base_attrs.push_back(
      attribute_use{qname("", "name"), qname(xs_ns, "NCName"), false, {}, {}});

  content_type base_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "BaseElement"), false,
                                  false, std::move(base_ct),
                                  std::move(base_attrs)));

  // Restricted type that prohibits "ref" — empty type_name signals prohibited
  std::vector<attribute_use> restricted_attrs;
  restricted_attrs.push_back(
      attribute_use{qname("", "ref"), qname{}, false, {}, {}});
  restricted_attrs.push_back(
      attribute_use{qname("", "name"), qname(xs_ns, "NCName"), true, {}, {}});

  complex_content cc(qname("urn:test", "BaseElement"),
                     derivation_method::restriction);
  content_type restricted_ct(content_kind::element_only, std::move(cc));
  s.add_complex_type(complex_type(qname("urn:test", "TopElement"), false, false,
                                  std::move(restricted_ct),
                                  std::move(restricted_attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  // Find the TopElement struct
  const cpp_struct* top = nullptr;
  for (const auto& f : files) {
    top = find_struct(f, "top_element");
    if (top) break;
  }
  REQUIRE(top != nullptr);

  // "ref" should be omitted (prohibited), "name" should be present
  bool has_ref = false;
  bool has_name = false;
  for (const auto& field : top->fields) {
    if (field.name == "ref") has_ref = true;
    if (field.name == "name") has_name = true;
    // No field should have type "void"
    CHECK(field.type.find("void") == std::string::npos);
  }
  CHECK_FALSE(has_ref);
  CHECK(has_name);
}

// Anonymous types synthesized from elements should not collide with named
// types.
TEST_CASE("codegen: anonymous type name does not collide with named type",
          "[codegen][void-fields]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Named complex type "any_type"
  content_type named_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "anyType"), false, true,
                                  std::move(named_ct)));

  // Element "any" with an anonymous complex type → synthesized "any_type"
  // This collides with the named type above after snake_case conversion.
  std::vector<attribute_use> elem_attrs;
  elem_attrs.push_back(
      attribute_use{qname("", "ns"), qname(xs_ns, "string"), false, {}, {}});

  content_type anon_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "any_type"), false, false,
                                  std::move(anon_ct), std::move(elem_attrs)));

  s.add_element(
      element_decl(qname("urn:test", "any"), qname("urn:test", "any_type")));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  // Both types should exist with distinct names
  cpp_writer writer;
  std::string header;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) header += writer.write(f);
  }
  // Should compile — no redefinition errors
  // Check that both struct names are present and distinct
  CHECK(header.find("struct any_type") != std::string::npos);
}

// When a type cannot be resolved (empty qname), codegen should not produce
// "void" — it should use a safe fallback type.
TEST_CASE("codegen: unresolvable type uses string fallback, not void",
          "[codegen][void-fields]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Attribute with empty type_name (unresolvable)
  std::vector<attribute_use> attrs;
  attrs.push_back(attribute_use{qname("", "mystery"), qname{}, false, {}, {}});

  content_type ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "Thing"), false, false,
                                  std::move(ct), std::move(attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  const cpp_struct* thing = nullptr;
  for (const auto& f : files) {
    thing = find_struct(f, "thing");
    if (thing) break;
  }
  REQUIRE(thing != nullptr);

  // The field should exist but NOT be typed "void"
  for (const auto& field : thing->fields) {
    CHECK(field.type.find("void") == std::string::npos);
  }
}

// ===== Choice cardinality consistency =====

// When a choice group has minOccurs=0 maxOccurs=1, the field is
// optional<variant<...>>.  The read function must use assignment (not
// push_back) and the write function must use if-has-value (not range-for).
// This test verifies that the generated source code compiles.
TEST_CASE("codegen: optional choice compiles correctly",
          "[codegen][choice-cardinality]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Child types for choice alternatives
  content_type sc_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "SimpleContentType"), false,
                                  false, std::move(sc_ct)));

  content_type cc_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "ComplexContentType"),
                                  false, false, std::move(cc_ct)));

  // Build a sequence containing:
  //   1. A required element "name"
  //   2. An optional choice (minOccurs=0, maxOccurs=1) of
  //      simpleContent/complexContent
  // This matches the XSD pattern where a choice group inside a sequence
  // has its own cardinality.
  model_group inner_choice(compositor_kind::choice);
  inner_choice.add_particle(
      particle(element_decl(qname("urn:test", "simpleContent"),
                            qname("urn:test", "SimpleContentType")),
               occurrence{1, 1}));
  inner_choice.add_particle(
      particle(element_decl(qname("urn:test", "complexContent"),
                            qname("urn:test", "ComplexContentType")),
               occurrence{1, 1}));

  model_group outer_seq(compositor_kind::sequence);
  outer_seq.add_particle(
      particle(element_decl(qname("urn:test", "name"), qname(xs_ns, "string")),
               occurrence{1, 1}));
  // The choice is optional (min=0, max=1)
  outer_seq.add_particle(
      particle(std::make_unique<model_group>(std::move(inner_choice)),
               occurrence{0, 1}));

  complex_content cc(qname(xs_ns, "anyType"), derivation_method::extension,
                     std::move(outer_seq));
  content_type parent_ct(content_kind::element_only, std::move(cc));

  s.add_complex_type(complex_type(qname("urn:test", "ParentType"), false, false,
                                  std::move(parent_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen_options opts;
  opts.mode = output_mode::split;
  opts.namespace_map["urn:test"] = "test";
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  // Write generated code for inspection
  cpp_writer writer;
  std::string header_code;
  std::string source_code;
  for (const auto& f : files) {
    if (f.kind == file_kind::header)
      header_code += writer.write(f);
    else
      source_code += writer.write(f);
  }

  INFO("SOURCE:\n" << source_code);
  // The choice field should be optional (uses type alias to optional<variant>)
  CHECK(header_code.find("std::optional<choice_element_type>") !=
        std::string::npos);

  // The read function should use assignment (=), not push_back
  CHECK(source_code.find("result.choice =") != std::string::npos);
  CHECK(source_code.find("result.choice.push_back") == std::string::npos);

  // The write function should use if-has-value, not range-for
  CHECK(source_code.find("if (value.choice)") != std::string::npos);
  CHECK(source_code.find("choice_item : value.choice") == std::string::npos);
}

// ===== Restriction attribute inheritance =====

// When a complex type restricts a base type, non-prohibited attributes
// from the base should be inherited.
TEST_CASE("codegen: restriction inherits non-prohibited base attributes",
          "[codegen][restriction]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Base type with several attributes
  std::vector<attribute_use> base_attrs;
  base_attrs.push_back(
      {qname("", "name"), qname(xs_ns, "NCName"), false, {}, {}});
  base_attrs.push_back(
      {qname("", "type"), qname(xs_ns, "QName"), false, {}, {}});
  base_attrs.push_back(
      {qname("", "ref"), qname(xs_ns, "QName"), false, {}, {}});
  base_attrs.push_back(
      {qname("", "nillable"), qname(xs_ns, "boolean"), false, {}, {}});

  content_type base_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "BaseElement"), false,
                                  false, std::move(base_ct),
                                  std::move(base_attrs)));

  // Restricted type: prohibits "ref", requires "name", inherits the rest
  std::vector<attribute_use> restr_attrs;
  // "ref" prohibited (empty type, not required)
  restr_attrs.push_back({qname("", "ref"), qname{}, false, {}, {}});
  // "name" made required
  restr_attrs.push_back(
      {qname("", "name"), qname(xs_ns, "NCName"), true, {}, {}});

  complex_content cc(qname("urn:test", "BaseElement"),
                     derivation_method::restriction);
  content_type restr_ct(content_kind::element_only, std::move(cc));
  s.add_complex_type(complex_type(qname("urn:test", "TopElement"), false, false,
                                  std::move(restr_ct), std::move(restr_attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  const cpp_struct* top = nullptr;
  for (const auto& f : files) {
    top = find_struct(f, "top_element");
    if (top) break;
  }
  REQUIRE(top != nullptr);

  // "name" should be present (explicitly listed, required)
  CHECK(find_field(*top, "name") != nullptr);

  // "type" and "nillable" should be inherited from the base
  // (not mentioned in the restriction, so inherited as-is)
  CHECK(find_field(*top, "type") != nullptr);
  CHECK(find_field(*top, "nillable") != nullptr);

  // "ref" should be absent (prohibited)
  CHECK(find_field(*top, "ref") == nullptr);
}

// Attributes from base type's attribute groups should also be inherited.
TEST_CASE("codegen: restriction inherits attributes from base attribute groups",
          "[codegen][restriction]") {
  schema s;
  s.set_target_namespace("urn:test");

  // An attribute group with "name" and "ref" and "form" attributes
  attribute_group_def defref(
      qname("urn:test", "defRef"),
      {attribute_use{qname("", "name"), qname(xs_ns, "NCName"), false, {}, {}},
       attribute_use{qname("", "ref"), qname(xs_ns, "QName"), false, {}, {}},
       attribute_use{
           qname("", "form"), qname(xs_ns, "string"), false, {}, {}}});
  s.add_attribute_group_def(std::move(defref));

  // Base type uses the attribute group + has a direct attribute
  content_type base_ct(content_kind::empty, std::monostate{});
  std::vector<attribute_use> base_attrs;
  base_attrs.push_back(
      {qname("", "type"), qname(xs_ns, "QName"), false, {}, {}});
  std::vector<attribute_group_ref> base_refs;
  base_refs.push_back({qname("urn:test", "defRef")});
  s.add_complex_type(complex_type(qname("urn:test", "BaseElem"), false, false,
                                  std::move(base_ct), std::move(base_attrs),
                                  std::move(base_refs)));

  // Restricted type: prohibits "ref", explicitly lists "name" as required.
  // "type" and "form" should be inherited (type from direct attrs, form
  // from the attribute group).
  std::vector<attribute_use> restr_attrs;
  restr_attrs.push_back({qname("", "ref"), qname{}, false, {}, {}});
  restr_attrs.push_back(
      {qname("", "name"), qname(xs_ns, "NCName"), true, {}, {}});

  complex_content cc(qname("urn:test", "BaseElem"),
                     derivation_method::restriction);
  content_type restr_ct(content_kind::element_only, std::move(cc));
  s.add_complex_type(complex_type(qname("urn:test", "TopElem"), false, false,
                                  std::move(restr_ct), std::move(restr_attrs)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  const cpp_struct* top = nullptr;
  for (const auto& f : files) {
    top = find_struct(f, "top_elem");
    if (top) break;
  }
  REQUIRE(top != nullptr);

  // "name" explicitly listed (required)
  CHECK(find_field(*top, "name") != nullptr);
  // "type" inherited from base's direct attributes
  CHECK(find_field(*top, "type") != nullptr);
  // "form" inherited from base's attribute group (defRef)
  CHECK(find_field(*top, "form") != nullptr);
  // "ref" prohibited
  CHECK(find_field(*top, "ref") == nullptr);
}

// ===== Abstract element substitution group expansion in content models =====

// When a content model contains a choice with an abstract element ref,
// the generated variant should include the substitution group members.
TEST_CASE("codegen: abstract element ref expands substitution group in choice",
          "[codegen][subst-group]") {
  schema s;
  s.set_target_namespace("urn:test");

  // Abstract base element "facet" with type "facetType"
  content_type facet_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "facetType"), false, false,
                                  std::move(facet_ct)));

  s.add_element(element_decl(qname("urn:test", "facet"),
                             qname("urn:test", "facetType"), false,
                             true)); // abstract=true

  // Substitution group members
  content_type enum_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "enumType"), false, false,
                                  std::move(enum_ct)));
  s.add_element(element_decl(qname("urn:test", "enumeration"),
                             qname("urn:test", "enumType"), false, false, {},
                             {}, qname("urn:test", "facet")));

  content_type pat_ct(content_kind::empty, std::monostate{});
  s.add_complex_type(complex_type(qname("urn:test", "patternType"), false,
                                  false, std::move(pat_ct)));
  s.add_element(element_decl(qname("urn:test", "pattern"),
                             qname("urn:test", "patternType"), false, false, {},
                             {}, qname("urn:test", "facet")));

  // A type with a content model that references the abstract "facet" element
  model_group choice(compositor_kind::choice);
  choice.add_particle(
      particle(element_ref{qname("urn:test", "facet")}, occurrence{1, 1}));

  model_group seq(compositor_kind::sequence);
  seq.add_particle(particle(std::make_unique<model_group>(std::move(choice)),
                            occurrence{0, xb::unbounded}));

  complex_content cc(qname(xs_ns, "anyType"), derivation_method::extension,
                     std::move(seq));
  content_type parent_ct(content_kind::element_only, std::move(cc));
  s.add_complex_type(complex_type(qname("urn:test", "RestrictionType"), false,
                                  false, std::move(parent_ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  // Find the RestrictionType struct
  const cpp_struct* restr = nullptr;
  for (const auto& f : files) {
    restr = find_struct(f, "restriction_type");
    if (restr) break;
  }
  REQUIRE(restr != nullptr);

  // The struct should have a choice field (the facet substitution group
  // expanded to enumType and patternType alternatives)
  const cpp_field* choice_field = find_field(*restr, "choice");
  REQUIRE(choice_field != nullptr);

  // The choice type should be a vector (repeating) of variant
  CHECK(choice_field->type.find("std::vector<") != std::string::npos);
  CHECK(choice_field->type.find("std::variant<") != std::string::npos);

  // Both substitution group members should be in the variant
  CHECK(choice_field->type.find("enum_type") != std::string::npos);
  CHECK(choice_field->type.find("pattern_type") != std::string::npos);
}

// ===== Empty string enumeration values =====

TEST_CASE("codegen: empty string enumeration value gets valid identifier",
          "[codegen][empty-enum]") {
  schema s;
  s.set_target_namespace("urn:test");

  // A simple type with an enumeration that includes the empty string
  facet_set facets;
  facets.enumeration = {"", "preserve", "default"};
  s.add_simple_type(simple_type(qname("urn:test", "SpaceType"),
                                simple_type_variety::atomic,
                                qname(xs_ns, "string"), std::move(facets)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();
  codegen gen(ss, types);
  auto files = gen.generate();

  const cpp_enum* space_enum = nullptr;
  for (const auto& f : files) {
    space_enum = find_enum(f, "space_type");
    if (space_enum) break;
  }
  REQUIRE(space_enum != nullptr);
  REQUIRE(space_enum->values.size() == 3);

  // The empty string value should have a non-empty C++ identifier
  CHECK(!space_enum->values[0].name.empty());
  // The XML value should still be the empty string
  CHECK(space_enum->values[0].xml_value.empty());
  // Other values should be normal
  CHECK(space_enum->values[1].name == "preserve");
  CHECK(space_enum->values[2].name == "default_");

  // The generated code should compile — verify via cpp_writer
  cpp_writer writer;
  std::string code;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) code += writer.write(f);
  }
  // Should not contain empty enum identifier pattern
  CHECK(code.find("{\n  ,") == std::string::npos);
}

// The test of a type alternative has one meaning (src/lib/cta_test.hpp): it
// is false when the attribute is absent.  The reader that xb generates must
// look for the attribute.  attribute_value() gives the empty string for an
// absent attribute, so `attribute_value(name) != "v"` is true for it.
TEST_CASE("read function for CTA: an absent attribute is not an empty value",
          "[codegen][cta][deserialization]") {
  schema s;
  s.set_target_namespace("http://example.com/test");

  std::vector<type_alternative> alts = {
      {std::string("@kind != 'a\"b'"),
       qname{"http://example.com/test", "AType"}},
      {std::string("@mode = ''"), qname{"http://example.com/test", "CType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/test", "item"},
                   qname{"http://example.com/test", "BaseType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/test", "AType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "CType"},
                                  false, false, content_type{}));
  s.add_complex_type(complex_type(qname{"http://example.com/test", "BaseType"},
                                  false, false, content_type{}));
  s.add_complex_type(
      complex_type(qname{"http://example.com/test", "ContainerType"}, false,
                   false, std::move(ct)));

  auto ss = make_schema_set(std::move(s));
  auto types = default_types();

  codegen gen(ss, types);
  auto files = gen.generate();

  auto* fn = find_function(files[0], "read_container_type");
  REQUIRE(fn != nullptr);
  // The reader scans the attributes, so that it can tell "absent" from "".
  CHECK(fn->body.find("attribute_count()") != std::string::npos);
  CHECK(fn->body.find("attribute_name(") != std::string::npos);
  // It does not compare the value of a name that it did not find.
  CHECK(fn->body.find("attribute_value(xb::qname") == std::string::npos);
  // A quote mark in the value stays inside the string literal of the code.
  CHECK(fn->body.find("!= \"a\\\"b\"") != std::string::npos);
}

using Catch::Matchers::ContainsSubstring;

TEST_CASE("element_bindings: one binding for each non-abstract global element",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:complexType name="Named"><xs:sequence>
    <xs:element name="a" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="named" type="Named"/>
  <xs:element name="anon"><xs:complexType><xs:sequence>
    <xs:element name="x" type="xs:string"/></xs:sequence></xs:complexType>
  </xs:element>
  <xs:element name="num" type="xs:int"/>
  <xs:element name="shape" type="Named" abstract="true"/>
</xs:schema>)";
  expat_reader reader(text);
  schema_parser parser;
  schema_set ss;
  ss.add(parser.parse(reader));
  ss.resolve();
  auto types = default_types();
  codegen gen(ss, types);

  const auto bindings = gen.element_bindings();

  std::map<std::string, element_binding> by_name;
  for (const auto& binding : bindings) {
    CHECK(binding.name.namespace_uri() == "urn:b");
    CHECK(binding.header == "b.hpp");
    by_name[binding.name.local_name()] = binding;
  }
  REQUIRE(by_name.size() == 3);
  REQUIRE(by_name.count("named") == 1);
  REQUIRE(by_name.count("anon") == 1);
  REQUIRE(by_name.count("num") == 1);

  // A simple type: the value type, the parse of the text, the tags.
  const auto& num = by_name.at("num");
  CHECK(num.cpp_type == "int32_t");
  CHECK(num.read_expression == "xb::read_simple<int32_t>(reader)");
  CHECK_THAT(num.write_statements,
             ContainsSubstring("writer.start_element(xb::qname{\"urn:b\", "
                               "\"num\"})"));
  CHECK_THAT(num.write_statements,
             ContainsSubstring("writer.namespace_declaration(\"\", "
                               "\"urn:b\")"));
  CHECK_THAT(num.write_statements, ContainsSubstring("writer.end_element()"));

  // A complex type: the generated struct, its read and write functions.
  const auto& named = by_name.at("named");
  CHECK(named.cpp_type == "b::named");
  CHECK_THAT(named.read_expression, ContainsSubstring("b::read_named(reader)"));
  CHECK_THAT(named.write_statements,
             ContainsSubstring("writer.start_element(xb::qname{\"urn:b\", "
                               "\"named\"})"));
  CHECK_THAT(named.write_statements,
             ContainsSubstring("writer.namespace_declaration(\"\", "
                               "\"urn:b\")"));
  CHECK_THAT(named.write_statements,
             ContainsSubstring("b::write_named(value, writer)"));
  CHECK_THAT(named.write_statements, ContainsSubstring("writer.end_element()"));

  // An anonymous complex type has a generated struct, too.
  const auto& anon = by_name.at("anon");
  CHECK_FALSE(anon.cpp_type.empty());
  CHECK_THAT(anon.cpp_type, ContainsSubstring("b::"));
  CHECK_THAT(anon.read_expression, ContainsSubstring("(reader)"));
}

TEST_CASE("element_bindings: an element without a namespace has no namespace "
          "declaration",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="num" type="xs:int"/>
  <xs:complexType name="Named"><xs:sequence>
    <xs:element name="a" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="named" type="Named"/>
</xs:schema>)";
  expat_reader reader(text);
  schema_parser parser;
  schema_set ss;
  ss.add(parser.parse(reader));
  ss.resolve();
  auto types = default_types();
  codegen gen(ss, types);

  const auto bindings = gen.element_bindings();

  REQUIRE(bindings.size() == 2);
  for (const auto& binding : bindings) {
    CHECK(binding.name.namespace_uri().empty());
    CHECK_THAT(binding.write_statements,
               ContainsSubstring("xb::qname{\"\", \"" +
                                 binding.name.local_name() + "\"}"));
    CHECK_THAT(binding.write_statements,
               !ContainsSubstring("namespace_declaration"));
    CHECK_THAT(binding.write_statements, ContainsSubstring("end_element()"));
  }
}

TEST_CASE("a schema with a global element: the main header includes the "
          "reader and the writer functions that the bindings need",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="n" type="xs:int"/>
</xs:schema>)";
  const std::string abstract_text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="n" type="xs:int" abstract="true"/>
</xs:schema>)";
  const auto includes_xml_io = [](const std::string& xsd, output_mode mode) {
    expat_reader reader(xsd);
    schema_parser parser;
    schema_set ss;
    ss.add(parser.parse(reader));
    ss.resolve();
    codegen_options opts;
    opts.mode = mode;
    const auto files = codegen(ss, default_types(), opts).generate();
    for (const auto& file : files) {
      if (file.filename != "generated.hpp") continue;
      for (const auto& include : file.includes)
        if (include.path == "\"xb/xml_io.hpp\"") return true;
    }
    return false;
  };
  for (const auto mode : {output_mode::header_only, output_mode::split,
                          output_mode::file_per_type}) {
    CHECK(includes_xml_io(text, mode));
    CHECK_FALSE(includes_xml_io(abstract_text, mode));
  }
}

namespace {

  // The number of includes of xb/xml_io.hpp in the file `filename`, or -1
  // when the output has no such file.
  int
  count_xml_io_includes(const std::string& xsd, output_mode mode,
                        const std::string& filename) {
    expat_reader reader(xsd);
    schema_parser parser;
    schema_set ss;
    ss.add(parser.parse(reader));
    ss.resolve();
    codegen_options opts;
    opts.mode = mode;
    const auto files = codegen(ss, default_types(), opts).generate();
    int count = -1;
    for (const auto& file : files) {
      if (file.filename != filename) continue;
      count = 0;
      for (const auto& include : file.includes)
        if (include.path == "\"xb/xml_io.hpp\"") ++count;
    }
    return count;
  }

} // namespace

TEST_CASE("the main header includes xb/xml_io.hpp exactly once in each output "
          "mode",
          "[codegen][binding]") {
  // The complex type gives functions, so the include list has xml_io
  // before the bindings add it. The element gives a binding.
  const std::string plain = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="a" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";
  const std::string namespaced = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="a" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";
  for (const auto mode : {output_mode::header_only, output_mode::split,
                          output_mode::file_per_type}) {
    CHECK(count_xml_io_includes(plain, mode, "generated.hpp") == 1);
    CHECK(count_xml_io_includes(namespaced, mode, "b.hpp") == 1);
  }
}

TEST_CASE("the umbrella header of file_per_type mode includes xb/xml_io.hpp",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:element name="n" type="xs:int"/>
</xs:schema>)";
  CHECK(count_xml_io_includes(text, output_mode::file_per_type, "b.hpp") == 1);
}

TEST_CASE("element_bindings: the parse call of a union element names the "
          "namespace of the union type",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:simpleType name="Num"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="n" type="Num"/>
</xs:schema>)";
  expat_reader reader(text);
  schema_parser parser;
  schema_set ss;
  ss.add(parser.parse(reader));
  ss.resolve();
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 1);
  CHECK_THAT(bindings[0].read_expression, ContainsSubstring("b::parse_num("));
}

TEST_CASE("element_binding names the variables of its C++ text",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="a" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
  <xs:element name="n" type="xs:int"/>
</xs:schema>)";
  expat_reader reader(text);
  schema_parser parser;
  schema_set ss;
  ss.add(parser.parse(reader));
  ss.resolve();
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 2);
  for (const auto& binding : bindings) {
    CHECK_THAT(binding.read_expression,
               ContainsSubstring(std::string("(") +
                                 element_binding::reader_variable + ")"));
    CHECK_THAT(binding.write_statements,
               ContainsSubstring(std::string(element_binding::writer_variable) +
                                 ".start_element("));
  }
  // The value of a complex element is written from the value variable.
  for (const auto& binding : bindings) {
    if (binding.name.local_name() != "t") continue;
    CHECK_THAT(binding.write_statements,
               ContainsSubstring(std::string("(") +
                                 element_binding::value_variable + ", " +
                                 element_binding::writer_variable + ")"));
  }
}

namespace {
  schema_set
  parse_schemas(const std::vector<std::string>& texts) {
    schema_set ss;
    for (const auto& text : texts) {
      expat_reader reader(text);
      schema_parser parser;
      ss.add(parser.parse(reader));
    }
    ss.resolve();
    return ss;
  }
} // namespace

// The binding of a named element.
static element_binding
binding_named(const std::vector<element_binding>& bindings,
              const std::string& local_name) {
  const auto found = std::find_if(bindings.begin(), bindings.end(),
                                  [&](const element_binding& b) {
                                    return b.name.local_name() == local_name;
                                  });
  REQUIRE(found != bindings.end());
  return *found;
}

// The text of the type aliases of the files that have a std::variant target.
static std::size_t
count_variant_aliases(const std::vector<cpp_file>& files) {
  std::size_t count = 0;
  for (const auto& file : files)
    for (const auto& ns : file.namespaces)
      for (const auto& decl : ns.declarations)
        if (const auto* a = std::get_if<cpp_type_alias>(&decl))
          if (a->target.rfind("std::variant<", 0) == 0) ++count;
  return count;
}

static const std::string union_schema_a = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:a"
           targetNamespace="urn:a">
  <xs:simpleType name="Num"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="n" type="Num"/>
</xs:schema>)";

TEST_CASE("two schemas in one namespace that share a union member list "
          "declare the union once",
          "[codegen][union]") {
  const std::string second = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:a"
           targetNamespace="urn:a">
  <xs:simpleType name="Count"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="c" type="Count"/>
</xs:schema>)";
  const auto ss = parse_schemas({union_schema_a, second});
  const auto types = default_types();
  const codegen gen(ss, types);

  const auto files = gen.generate();
  REQUIRE(files.size() == 1);
  CHECK(count_variant_aliases(files) == 1);
  const auto* first = find_alias(files[0], "num");
  REQUIRE(first != nullptr);
  CHECK(first->target == "std::variant<int32_t, std::string>");
  const auto* alias = find_alias(files[0], "count");
  REQUIRE(alias != nullptr);
  CHECK(alias->target == "num");

  const auto bindings = gen.element_bindings();
  CHECK(binding_named(bindings, "c").read_expression ==
        "a::parse_num(xb::read_text(reader))");
}

TEST_CASE("two schemas in two namespaces that share a union member list "
          "declare the union once",
          "[codegen][union]") {
  const std::string second = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:simpleType name="Count"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="c" type="Count"/>
</xs:schema>)";
  const auto ss = parse_schemas({union_schema_a, second});
  const auto types = default_types();
  const codegen gen(ss, types);

  const auto files = gen.generate();
  REQUIRE(files.size() == 2);
  CHECK(count_variant_aliases(files) == 1);
  const auto* alias = find_alias(files[1], "count");
  REQUIRE(alias != nullptr);
  CHECK(alias->target == "num");
}

// Known defect (issue 74 of ISSUES.org; remove the [!shouldfail] tag when it
// is fixed): the read code of the second schema names the namespace of
// the second schema (b::parse_num), and namespace b has no parse_num. The
// first schema declares the parse function (a::parse_num). The alias
// "using count = num;" in namespace b has the same fault. This test states
// the intended law.
TEST_CASE("the read code of a union that two namespaces share names the "
          "parse function of the first",
          "[codegen][union][!shouldfail]") {
  const std::string second = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:simpleType name="Count"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="c" type="Count"/>
</xs:schema>)";
  const auto ss = parse_schemas({union_schema_a, second});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  CHECK(binding_named(bindings, "c").read_expression ==
        "a::parse_num(xb::read_text(reader))");
}

static const std::string types_schema_a = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:a"
           targetNamespace="urn:a">
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="x" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:simpleType name="Color"><xs:restriction base="xs:string">
    <xs:enumeration value="red"/><xs:enumeration value="green"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="Num"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="e" type="T"/>
  <xs:element name="col" type="Color"/>
  <xs:element name="n" type="Num"/>
  <xs:element name="anon"><xs:complexType><xs:sequence>
    <xs:element name="y" type="xs:string"/></xs:sequence></xs:complexType>
  </xs:element>
</xs:schema>)";

TEST_CASE("element_bindings: exact names of the bindings of one schema",
          "[codegen][binding]") {
  const auto ss = parse_schemas({types_schema_a});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 4);

  const auto named = binding_named(bindings, "e");
  CHECK(named.cpp_type == "a::t");
  CHECK(named.header == "a.hpp");
  CHECK(named.read_expression == "a::read_t(reader)");

  const auto anon = binding_named(bindings, "anon");
  CHECK(anon.cpp_type == "a::anon_type");
  CHECK(anon.header == "a.hpp");
  CHECK(anon.read_expression == "a::read_anon_type(reader)");
}

TEST_CASE("element_bindings: the whole write statements of an enumeration "
          "element and of a union element",
          "[codegen][binding]") {
  const auto ss = parse_schemas({types_schema_a});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();

  const auto color = binding_named(bindings, "col");
  CHECK(color.cpp_type == "a::color");
  CHECK(color.read_expression == "a::color_from_string(xb::read_text(reader))");
  CHECK(color.write_statements ==
        "writer.start_element(xb::qname{\"urn:a\", \"col\"});\n"
        "writer.namespace_declaration(\"\", \"urn:a\");\n"
        "writer.characters(std::string(a::to_string(value)));\n"
        "writer.end_element();\n");

  const auto number = binding_named(bindings, "n");
  CHECK(number.cpp_type == "a::num");
  CHECK(number.read_expression == "a::parse_num(xb::read_text(reader))");
  CHECK(number.write_statements ==
        "writer.start_element(xb::qname{\"urn:a\", \"n\"});\n"
        "writer.namespace_declaration(\"\", \"urn:a\");\n"
        "writer.characters(a::format(value));\n"
        "writer.end_element();\n");
}

TEST_CASE("element_bindings: two schemas, a type of another namespace and "
          "the header of the second schema",
          "[codegen][binding]") {
  const std::string second = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:a="urn:a"
           xmlns="urn:b" targetNamespace="urn:b">
  <xs:import namespace="urn:a"/>
  <xs:element name="f" type="a:T"/>
  <xs:element name="g" type="a:Color"/>
</xs:schema>)";
  const auto ss = parse_schemas({types_schema_a, second});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 6);

  const auto f = binding_named(bindings, "f");
  CHECK(f.name == qname("urn:b", "f"));
  CHECK(f.cpp_type == "a::t");
  CHECK(f.header == "b.hpp");
  CHECK(f.read_expression == "a::read_t(reader)");
  CHECK(f.write_statements ==
        "writer.start_element(xb::qname{\"urn:b\", \"f\"});\n"
        "writer.namespace_declaration(\"\", \"urn:b\");\n"
        "a::write_t(value, writer);\n"
        "writer.end_element();\n");

  const auto g = binding_named(bindings, "g");
  CHECK(g.cpp_type == "a::color");
  CHECK(g.header == "b.hpp");
  CHECK(g.read_expression == "a::color_from_string(xb::read_text(reader))");
  // The first schema keeps its own header.
  CHECK(binding_named(bindings, "e").header == "a.hpp");
}

TEST_CASE("element_bindings: the header_suffix option gives the header",
          "[codegen][binding]") {
  const auto ss = parse_schemas({types_schema_a});
  const auto types = default_types();
  codegen_options options;
  options.header_suffix = ".h";
  const auto bindings = codegen(ss, types, options).element_bindings();
  REQUIRE(bindings.size() == 4);
  for (const auto& binding : bindings)
    CHECK(binding.header == "a.h");
}

static const std::string collision_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:c"
           targetNamespace="urn:c">
  <xs:complexType name="fooType"><xs:sequence>
    <xs:element name="p" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="foo"><xs:complexType><xs:sequence>
    <xs:element name="q" type="xs:string"/></xs:sequence></xs:complexType>
  </xs:element>
  <xs:element name="bar" type="fooType"/>
</xs:schema>)";

TEST_CASE("element_bindings: a named type and an anonymous type with one "
          "C++ name get two names",
          "[codegen][binding]") {
  const auto ss = parse_schemas({collision_schema});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 2);

  const auto foo = binding_named(bindings, "foo");
  CHECK(foo.cpp_type == "c::foo_type_2");
  CHECK(foo.read_expression == "c::read_foo_type_2(reader)");
  const auto bar = binding_named(bindings, "bar");
  CHECK(bar.cpp_type == "c::foo_type");
  CHECK(bar.read_expression == "c::read_foo_type(reader)");
}

// ISSUES.org issue 73: the generator writes the read and write functions of
// only one of the two types, so the function that the binding of "bar"
// names does not exist. This test states the intended law. Remove the
// [!shouldfail] tag when issue 73 is fixed.
TEST_CASE("every function that a binding names exists in the generated code",
          "[codegen][binding][!shouldfail]") {
  const auto ss = parse_schemas({collision_schema});
  const auto types = default_types();
  const codegen gen(ss, types);
  const auto files = gen.generate();
  REQUIRE(files.size() == 1);
  CHECK(find_function(files[0], "read_foo_type") != nullptr);
  CHECK(find_function(files[0], "write_foo_type") != nullptr);
  CHECK(find_function(files[0], "read_foo_type_2") != nullptr);
  CHECK(find_function(files[0], "write_foo_type_2") != nullptr);
}

TEST_CASE("the main header includes xb/xml_io.hpp when a bound element comes "
          "after an abstract one, and when it comes before",
          "[codegen][binding]") {
  const std::string abstract_first = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:element name="n" type="xs:int" abstract="true"/>
  <xs:element name="m" type="xs:int"/>
</xs:schema>)";
  const std::string bound_first = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:element name="m" type="xs:int"/>
  <xs:element name="n" type="xs:int" abstract="true"/>
</xs:schema>)";
  for (const auto mode : {output_mode::header_only, output_mode::split,
                          output_mode::file_per_type}) {
    CHECK(count_xml_io_includes(abstract_first, mode, "b.hpp") == 1);
    CHECK(count_xml_io_includes(bound_first, mode, "b.hpp") == 1);
  }
}

TEST_CASE("two namespaces that each declare a union of a:Color and xs:string: "
          "the bindings and generate use the first union",
          "[codegen][union][binding][!shouldfail]") {
  // Known defect (issue 74 of ISSUES.org; remove the [!shouldfail] tag when
  // it is fixed). The unions have one member list. generate resolves the
  // members of the second union from namespace b ("a::color") and those of
  // the first from namespace a ("color"), so it declares two unions. The
  // bindings resolve both from outside any namespace, take the first union
  // for both, and name its parse function in namespace b (b::parse_mix),
  // which does not exist. This test states the intended law.
  const std::string first = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:a"
           targetNamespace="urn:a">
  <xs:simpleType name="Color"><xs:restriction base="xs:string">
    <xs:enumeration value="red"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Mix"><xs:union memberTypes="Color xs:string"/>
  </xs:simpleType>
  <xs:element name="m" type="Mix"/>
</xs:schema>)";
  const std::string second = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:a="urn:a"
           xmlns="urn:b" targetNamespace="urn:b">
  <xs:import namespace="urn:a"/>
  <xs:simpleType name="Other"><xs:union memberTypes="a:Color xs:string"/>
  </xs:simpleType>
  <xs:element name="o" type="Other"/>
</xs:schema>)";
  const auto ss = parse_schemas({first, second});
  const auto types = default_types();
  const codegen gen(ss, types);

  const auto files = gen.generate();
  REQUIRE(files.size() == 2);
  CHECK(count_variant_aliases(files) == 1);
  const auto* alias = find_alias(files[1], "other");
  REQUIRE(alias != nullptr);
  CHECK(alias->target == "mix");
  CHECK(binding_named(gen.element_bindings(), "o").read_expression ==
        "a::parse_mix(xb::read_text(reader))");
}

TEST_CASE("element_bindings: a named type, an anonymous type and a second "
          "named type with one C++ name get three names",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:c"
           targetNamespace="urn:c">
  <xs:complexType name="fooType"><xs:sequence>
    <xs:element name="p" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="foo"><xs:complexType><xs:sequence>
    <xs:element name="q" type="xs:string"/></xs:sequence></xs:complexType>
  </xs:element>
  <xs:complexType name="FooType"><xs:sequence>
    <xs:element name="r" type="xs:string"/></xs:sequence></xs:complexType>
  <xs:element name="bar" type="fooType"/>
  <xs:element name="baz" type="FooType"/>
</xs:schema>)";
  const auto ss = parse_schemas({text});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 3);
  CHECK(binding_named(bindings, "bar").cpp_type == "c::foo_type");
  // The schema lists the anonymous type after the named types, so the
  // second named type gets the suffix 2 and the anonymous type the suffix 3.
  CHECK(binding_named(bindings, "baz").cpp_type == "c::foo_type_2");
  CHECK(binding_named(bindings, "foo").cpp_type == "c::foo_type_3");
}

TEST_CASE("element_bindings: the whole write statements of a simple element "
          "and of an anonymous complex element",
          "[codegen][binding]") {
  const std::string text = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b">
  <xs:element name="anon"><xs:complexType><xs:sequence>
    <xs:element name="x" type="xs:string"/></xs:sequence></xs:complexType>
  </xs:element>
  <xs:element name="num" type="xs:int"/>
</xs:schema>)";
  const auto ss = parse_schemas({text});
  const auto types = default_types();
  const auto bindings = codegen(ss, types).element_bindings();
  REQUIRE(bindings.size() == 2);

  CHECK(binding_named(bindings, "num").write_statements ==
        "writer.start_element(xb::qname{\"urn:b\", \"num\"});\n"
        "writer.namespace_declaration(\"\", \"urn:b\");\n"
        "writer.characters(xb::format(value));\n"
        "writer.end_element();\n");
  CHECK(binding_named(bindings, "anon").write_statements ==
        "writer.start_element(xb::qname{\"urn:b\", \"anon\"});\n"
        "writer.namespace_declaration(\"\", \"urn:b\");\n"
        "b::write_anon_type(value, writer);\n"
        "writer.end_element();\n");
}
