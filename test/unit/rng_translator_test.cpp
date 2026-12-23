#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_parser.hpp>
#include <xb/rng_simplify.hpp>
#include <xb/rng_translator.hpp>
#include <xb/validation/document_check.hpp>

using namespace xb;
using namespace xb::rng;

static const std::string xsd_dt = "http://www.w3.org/2001/XMLSchema-datatypes";

// Helper: build a simple grammar with a start element pointing to a define
static pattern
make_grammar(const std::string& start_name, std::vector<define> defs) {
  return pattern(grammar_pattern{
      make_pattern(ref_pattern{start_name}), std::move(defs), {}});
}

// -- element with text content → complex type with simple content -------------

TEST_CASE("translate: element with text → element decl + complex type",
          "[rng_translator]") {
  std::vector<define> defs;
  defs.push_back(define{
      "doc", combine_method::none,
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "doc"}),
                                   make_pattern(text_pattern{})})});

  auto p = make_grammar("doc", std::move(defs));
  auto ss = rng_translate(p);

  CHECK(ss.schemas().size() == 1);
  const auto& s = ss.schemas()[0];
  CHECK(s.elements().size() >= 1);
  CHECK(s.elements()[0].name() == qname("urn:test", "doc"));
}

// -- element with child elements → complex type with sequence -----------------

TEST_CASE("translate: element with children → complex type with sequence",
          "[rng_translator]") {
  // doc { name: text, email: text }
  auto content = make_pattern(group_pattern{
      make_pattern(
          element_pattern{name_class(specific_name{"urn:test", "name"}),
                          make_pattern(text_pattern{})}),
      make_pattern(
          element_pattern{name_class(specific_name{"urn:test", "email"}),
                          make_pattern(text_pattern{})})});

  std::vector<define> defs;
  defs.push_back(define{
      "doc", combine_method::none,
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "doc"}),
                                   std::move(content)})});

  auto p = make_grammar("doc", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  // Should have a complex type for doc
  CHECK(!s.complex_types().empty());
  // Should have element declarations
  CHECK(s.elements().size() >= 1);
}

// -- element with attribute ---------------------------------------------------

TEST_CASE("translate: element with attribute → attribute_use",
          "[rng_translator]") {
  auto content = make_pattern(group_pattern{
      make_pattern(attribute_pattern{
          name_class(specific_name{"", "type"}),
          make_pattern(data_pattern{xsd_dt, "string", {}, nullptr})}),
      make_pattern(text_pattern{})});

  std::vector<define> defs;
  defs.push_back(define{
      "card", combine_method::none,
      make_pattern(element_pattern{
          name_class(specific_name{"urn:test", "card"}), std::move(content)})});

  auto p = make_grammar("card", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  REQUIRE(!s.complex_types().empty());
  // Find the complex type for card
  const complex_type* ct = nullptr;
  for (const auto& t : s.complex_types()) {
    if (t.name().local_name() == "card") {
      ct = &t;
      break;
    }
  }
  REQUIRE(ct != nullptr);
  CHECK(ct->attributes().size() >= 1);
  CHECK(ct->attributes()[0].name.local_name() == "type");
  CHECK(ct->attributes()[0].required == true);
}

// -- data type → simple type --------------------------------------------------

TEST_CASE("translate: data type maps to XSD type", "[rng_translator]") {
  std::vector<define> defs;
  defs.push_back(
      define{"qty", combine_method::none,
             make_pattern(element_pattern{
                 name_class(specific_name{"urn:test", "qty"}),
                 make_pattern(data_pattern{xsd_dt, "integer", {}, nullptr})})});

  auto p = make_grammar("qty", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  REQUIRE(s.elements().size() >= 1);
  // The element should reference the XSD integer type
  CHECK(s.elements()[0].type_name().local_name() == "integer");
}

// -- choice → choice compositor -----------------------------------------------

TEST_CASE("translate: choice → model_group with choice compositor",
          "[rng_translator]") {
  auto choice_content = make_pattern(choice_pattern{
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "a"}),
                                   make_pattern(text_pattern{})}),
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "b"}),
                                   make_pattern(text_pattern{})})});

  std::vector<define> defs;
  defs.push_back(define{"root", combine_method::none,
                        make_pattern(element_pattern{
                            name_class(specific_name{"urn:test", "root"}),
                            std::move(choice_content)})});

  auto p = make_grammar("root", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  REQUIRE(!s.complex_types().empty());
  // The root type should have a choice content model
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "root") {
      auto* cc = std::get_if<complex_content>(&ct.content().detail);
      REQUIRE(cc != nullptr);
      REQUIRE(cc->content_model.has_value());
      CHECK(cc->content_model->compositor() == compositor_kind::choice);
    }
  }
}

// -- interleave → interleave compositor ---------------------------------------

TEST_CASE("translate: interleave → model_group with interleave compositor",
          "[rng_translator]") {
  auto il_content = make_pattern(interleave_pattern{
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "x"}),
                                   make_pattern(text_pattern{})}),
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "y"}),
                                   make_pattern(text_pattern{})})});

  std::vector<define> defs;
  defs.push_back(define{"unord", combine_method::none,
                        make_pattern(element_pattern{
                            name_class(specific_name{"urn:test", "unord"}),
                            std::move(il_content)})});

  auto p = make_grammar("unord", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "unord") {
      auto* cc = std::get_if<complex_content>(&ct.content().detail);
      REQUIRE(cc != nullptr);
      REQUIRE(cc->content_model.has_value());
      CHECK(cc->content_model->compositor() == compositor_kind::interleave);
    }
  }
}

// -- oneOrMore → occurrence {1, unbounded} ------------------------------------

TEST_CASE("translate: oneOrMore → particle with unbounded occurrence",
          "[rng_translator]") {
  auto content = make_pattern(one_or_more_pattern{make_pattern(
      element_pattern{name_class(specific_name{"urn:test", "item"}),
                      make_pattern(text_pattern{})})});

  std::vector<define> defs;
  defs.push_back(define{
      "list", combine_method::none,
      make_pattern(element_pattern{
          name_class(specific_name{"urn:test", "list"}), std::move(content)})});

  auto p = make_grammar("list", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "list") {
      auto* cc = std::get_if<complex_content>(&ct.content().detail);
      REQUIRE(cc != nullptr);
      REQUIRE(cc->content_model.has_value());
      // Check that at least one particle has unbounded occurrence
      bool found_unbounded = false;
      for (const auto& part : cc->content_model->particles()) {
        if (part.occurs.is_unbounded()) found_unbounded = true;
      }
      CHECK(found_unbounded);
    }
  }
}

// -- optional → particle with {0, 1} occurrence ------------------------------

TEST_CASE("translate: choice(p, empty) → particle with optional occurrence",
          "[rng_translator]") {
  // After simplification, optional becomes choice(p, empty)
  auto content = make_pattern(choice_pattern{
      make_pattern(element_pattern{name_class(specific_name{"urn:test", "opt"}),
                                   make_pattern(text_pattern{})}),
      make_pattern(empty_pattern{})});

  std::vector<define> defs;
  defs.push_back(define{
      "root", combine_method::none,
      make_pattern(element_pattern{
          name_class(specific_name{"urn:test", "root"}), std::move(content)})});

  auto p = make_grammar("root", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "root") {
      auto* cc = std::get_if<complex_content>(&ct.content().detail);
      REQUIRE(cc != nullptr);
      REQUIRE(cc->content_model.has_value());
      // Should have a particle with {0,1} for the optional element
      bool found_optional = false;
      for (const auto& part : cc->content_model->particles()) {
        if (part.occurs.min_occurs == 0 && part.occurs.max_occurs == 1)
          found_optional = true;
      }
      CHECK(found_optional);
    }
  }
}

// -- ref linking: define with ref → proper type linking -----------------------

TEST_CASE("translate: ref in body links to correct type", "[rng_translator]") {
  std::vector<define> defs;
  // Define "item" as element
  defs.push_back(define{"item", combine_method::none,
                        make_pattern(element_pattern{
                            name_class(specific_name{"urn:test", "item"}),
                            make_pattern(text_pattern{})})});
  // Define "container" referencing "item"
  defs.push_back(define{"container", combine_method::none,
                        make_pattern(element_pattern{
                            name_class(specific_name{"urn:test", "container"}),
                            make_pattern(ref_pattern{"item"})})});

  auto p = make_grammar("container", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  REQUIRE(s.elements().size() == 1);
  CHECK(s.elements()[0].name() == qname("urn:test", "container"));
  auto& cc =
      std::get<complex_content>(s.complex_types().at(0).content().detail);
  REQUIRE(cc.content_model);
  CHECK(
      std::get<element_decl>(cc.content_model->particles().at(0).term).name() ==
      qname("urn:test", "item"));
}

// -- particle deduplication: interleave with repeated element names
// ------------

TEST_CASE(
    "translate: interleave with duplicate elements deduplicates particles",
    "[rng_translator]") {
  // Simulate what DocBook produces: interleave with the same element appearing
  // in multiple branches (e.g., imagedata appearing 3x in imageobject).
  // The translator should deduplicate to one particle per element qname.
  auto content = make_pattern(interleave_pattern{
      make_pattern(group_pattern{
          make_pattern(
              element_pattern{name_class(specific_name{"urn:test", "child"}),
                              make_pattern(text_pattern{})}),
          make_pattern(
              element_pattern{name_class(specific_name{"urn:test", "child"}),
                              make_pattern(text_pattern{})})}),
      make_pattern(
          element_pattern{name_class(specific_name{"urn:test", "child"}),
                          make_pattern(text_pattern{})})});

  std::vector<define> defs;
  defs.push_back(define{"parent", combine_method::none,
                        make_pattern(element_pattern{
                            name_class(specific_name{"urn:test", "parent"}),
                            std::move(content)})});

  auto p = make_grammar("parent", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "parent") {
      auto* cc = std::get_if<complex_content>(&ct.content().detail);
      REQUIRE(cc != nullptr);
      REQUIRE(cc->content_model.has_value());
      // Should have exactly 1 particle (deduplicated), not 3
      CHECK(cc->content_model->particles().size() == 1);
      // The deduplicated particle should allow unbounded occurrences
      CHECK(cc->content_model->particles()[0].occurs.is_unbounded());
    }
  }
}

// -- attribute deduplication: interleave with repeated attributes
// --------------

TEST_CASE("translate: interleave with duplicate attributes deduplicates",
          "[rng_translator]") {
  // RNG interleave flattening can produce duplicate attributes (e.g.,
  // "units" appearing in multiple interleaved groups from DocBook).
  auto content = make_pattern(interleave_pattern{
      make_pattern(group_pattern{
          make_pattern(attribute_pattern{
              name_class(specific_name{"", "lang"}),
              make_pattern(data_pattern{xsd_dt, "string", {}, nullptr})}),
          make_pattern(
              element_pattern{name_class(specific_name{"urn:test", "x"}),
                              make_pattern(text_pattern{})})}),
      make_pattern(attribute_pattern{
          name_class(specific_name{"", "lang"}),
          make_pattern(data_pattern{xsd_dt, "string", {}, nullptr})})});

  std::vector<define> defs;
  defs.push_back(define{
      "item", combine_method::none,
      make_pattern(element_pattern{
          name_class(specific_name{"urn:test", "item"}), std::move(content)})});

  auto p = make_grammar("item", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "item") {
      // Should have exactly 1 attribute (deduplicated), not 2
      CHECK(ct.attributes().size() == 1);
      CHECK(ct.attributes()[0].name.local_name() == "lang");
    }
  }
}

// -- mixed content detection: interleave(content, text) -----------------------

TEST_CASE("translate: interleave with text detects mixed content",
          "[rng_translator]") {
  // After RNG simplification, mixed { element x { text } } becomes:
  //   interleave(element(x, text), text)
  // The translator must detect this as mixed content.
  auto content = make_pattern(
      interleave_pattern{make_pattern(element_pattern{
                             name_class(specific_name{"urn:test", "bold"}),
                             make_pattern(text_pattern{})}),
                         make_pattern(text_pattern{})});

  std::vector<define> defs;
  defs.push_back(define{
      "para", combine_method::none,
      make_pattern(element_pattern{
          name_class(specific_name{"urn:test", "para"}), std::move(content)})});

  auto p = make_grammar("para", std::move(defs));
  auto ss = rng_translate(p);

  const auto& s = ss.schemas()[0];
  for (const auto& ct : s.complex_types()) {
    if (ct.name().local_name() == "para") {
      CHECK(ct.mixed() == true);
      CHECK(ct.content().kind == content_kind::mixed);
    }
  }
}

namespace {
  pattern
  xml_pattern(const std::string& body) {
    expat_reader reader(body);
    return rng_xml_parser{}.parse(reader);
  }

  void
  check_list(pattern input, bool numeric = false) {
    auto ss = rng_translate(rng_simplify(std::move(input)));
    auto& s = ss.schemas().at(0);
    REQUIRE(s.elements().size() == 1);
    CHECK(s.elements()[0].name() == qname("", "list"));
    auto& model =
        std::get<complex_content>(s.complex_types().at(0).content().detail)
            .content_model;
    REQUIRE(model);
    auto& n = std::get<element_decl>(model->particles().at(0).term);
    CHECK(n.type_name() == qname("http://www.w3.org/2001/XMLSchema",
                                 numeric ? "int" : "string"));
    using namespace validation;
    auto g = grammar::compile(ss);
    CHECK(check_document(g, "<list><n>42</n></list>").outcome ==
          document_outcome::valid);
    CHECK(check_document(g, "<list><n>abc</n></list>").outcome ==
          (numeric ? document_outcome::invalid : document_outcome::valid));
    auto standalone = check_document(g, "<n>42</n>");
    REQUIRE(standalone.errors.size() == 1);
    CHECK(standalone.errors.front().message == "The element is not declared.");
    auto missing = check_document(g, "<list/>");
    REQUIRE(missing.errors.size() == 1);
    CHECK(missing.errors.front().message ==
          "The content is incomplete. Expected: n.");
  }
} // namespace

TEST_CASE("compact datatype bindings survive conversion and validation") {
  const std::string start = "start = element list { element n { xsd:int }+ }";
  rng_compact_parser parser;
  using Catch::Matchers::ContainsSubstring;
  CHECK_THROWS_WITH(parser.parse("datatypes xsd = 'urn:other' " + start),
                    ContainsSubstring("conflicting datatype prefix xsd"));
  CHECK_THROWS_WITH(parser.parse("element n { unbound:int }"),
                    ContainsSubstring("undeclared datatype prefix unbound"));
  CHECK_THROWS_WITH(
      parser.parse(
          "datatypes p = 'urn:a' datatypes p = 'urn:b' element n { p:int }"),
      ContainsSubstring("conflicting datatype prefix p"));
  check_list(parser.parse(start), true);
  check_list(parser.parse("datatypes xsd = '" + xsd_dt + "' " + start), true);
}

TEST_CASE("only the start element is a document root") {
  const std::string body = "element list { element n { text } }";
  SECTION("bare compact") { check_list(rng_compact_parser{}.parse(body)); }
  SECTION("explicit compact") {
    check_list(rng_compact_parser{}.parse("start = " + body));
  }
  const std::string ns = " xmlns='http://relaxng.org/ns/structure/1.0'>";
  const std::string child = "<element name='n'><text/></element></element>";
  const auto root = "<element name='list'>" + child;
  SECTION("bare XML") {
    check_list(xml_pattern("<element name='list'" + ns + child));
  }
  SECTION("inline") {
    check_list(
        xml_pattern("<grammar" + ns + "<start>" + root + "</start></grammar>"));
  }
  SECTION("reference") {
    check_list(xml_pattern("<grammar" + ns +
                           "<start><ref name='r'/></start><define name='r'>" +
                           root + "</define></grammar>"));
  }
  SECTION("shadowed definition and parent reference") {
    check_list(xml_pattern("<grammar" + ns +
                           "<start><grammar><start><ref name='r'/></start>"
                           "<define name='r'><element name='list'><parentRef "
                           "name='r'/></element></define></grammar></start>"
                           "<define name='r'><element "
                           "name='n'><text/></element></define></grammar>"));
  }
}

TEST_CASE("recursive start choices expose only their first elements") {
  auto p = rng_compact_parser{}.parse(
      "start = nodes nodes = element a { nodes? } | b b = element b { inner } "
      "inner = element c { empty } unused = element d { empty }");
  auto ss = rng_translate(rng_simplify(std::move(p)));
  REQUIRE(ss.schemas()[0].elements().size() == 2);
  using namespace validation;
  auto g = grammar::compile(ss);
  CHECK(check_document(g, "<a><a/></a>").outcome == document_outcome::valid);
  CHECK(check_document(g, "<b><c/></b>").outcome == document_outcome::valid);
  CHECK(check_document(g, "<c/>").outcome == document_outcome::invalid);
  CHECK(check_document(g, "<d/>").outcome == document_outcome::invalid);
}

TEST_CASE(
    "compact resources inherit a base URI and keep their definition scope") {
  auto p = rng_compact_parser{}.parse(
      "include 'parts/base.rnc' {item = element n { text }}",
      "mem://host/main.rnc");
  auto resolved = rng_simplify(std::move(p), [](const std::string& uri) {
    CHECK(uri == "mem://host/parts/base.rnc");
    return "start = element list { item } item = empty";
  });
  check_list(std::move(resolved));
}

TEST_CASE(
    "compact graphs preserve positions when a parent reference is rebound") {
  auto p = rng_compact_parser{}.parse(
      "start = grammar {\n  start = parent r\n}\nr = element doc { empty }",
      "example.rnc");
  auto result = rng_simplify(std::move(p));
  auto& start = result.get<grammar_pattern>().start;
  REQUIRE(start->holds<ref_pattern>());
  CHECK(start->location.uri == "example.rnc");
  CHECK(start->location.line == 2);
  CHECK(start->location.column == 10);
}

TEST_CASE("a referenced sequence keeps the exact number of local children") {
  auto p =
      rng_compact_parser{}.parse("start = element r { items } items = item, "
                                 "item, item item = element n { empty }");
  auto ss = rng_translate(rng_simplify(std::move(p)));
  auto g = validation::grammar::compile(ss);
  CHECK(validation::check_document(g, "<r><n/><n/><n/></r>").outcome ==
        validation::document_outcome::valid);
  CHECK(validation::check_document(g, "<r><n/><n/></r>").outcome ==
        validation::document_outcome::invalid);
  CHECK(validation::check_document(g, "<r><n/><n/><n/><n/></r>").outcome ==
        validation::document_outcome::invalid);
}

TEST_CASE("same-name alternatives in a group do not add their counts") {
  auto p = rng_compact_parser{}.parse(
      "start = element image { attribute id { text }, content } "
      "content = element data { empty } | element data { empty }");
  auto ss = rng_translate(rng_simplify(std::move(p)));
  auto g = validation::grammar::compile(ss);
  CHECK(
      validation::check_document(g, "<image id='1'><data/></image>").outcome ==
      validation::document_outcome::valid);
}
