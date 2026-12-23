#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <xb/expat_reader.hpp>
#include <xb/namespace_uri.hpp>
#include <xb/schematron_overlay.hpp>
#include <xb/schematron_parser.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>

namespace {
  using namespace xb;
  enum class result { passed, fired, unsupported };

  std::string
  fixture(const std::string& file) {
    std::ifstream in(std::string(SCHEMATRON_DATA) + "/" + file);
    REQUIRE(in.good());
    return {std::istreambuf_iterator<char>(in), {}};
  }

  schema_set
  parcels(const std::string& uri) {
    schema s;
    s.set_target_namespace(uri);
    attribute_use state;
    state.name = qname("", "state");
    state.type_name = qname(namespace_uri::xsd, "string");
    const qname type(uri, "Parcel");
    s.add_complex_type(
        complex_type(type, false, false, content_type{}, {state}));
    s.add_element(element_decl(qname(uri, "parcel"), type));
    schema_set schemas;
    schemas.add(std::move(s));
    schemas.resolve();
    return schemas;
  }

  schematron::schema
  rules(const std::string& file) {
    expat_reader reader(fixture(file));
    return schematron_parser().parse(reader);
  }

  result
  evaluate(const schematron::schema& sch, const std::string& uri,
           const std::string& xml) {
    auto schemas = parcels(uri);
    const auto overlay = schematron_overlay(schemas, sch);
    if (overlay.rules_unmatched) return result::unsupported;
    REQUIRE(overlay.rules_matched == 1);
    try {
      const auto grammar = validation::grammar::compile(schemas);
      const auto checked = validation::check_document(grammar, xml, 1);
      if (checked.outcome == validation::document_outcome::valid)
        return result::passed;
      REQUIRE(checked.outcome == validation::document_outcome::invalid);
      REQUIRE(checked.errors.size() == 1);
      REQUIRE(checked.errors.front().message == "Element assertion failed.");
      return result::fired;
    } catch (const unsupported_schema& e) {
      std::cout << "unsupported: " << e.what() << '\n';
      return result::unsupported;
    }
  }
} // namespace

TEST_CASE("ISO/IEC 19757-3:2016 overlay fixtures") {
  for (const std::string kind : {"assert", "report"}) {
    CAPTURE(kind);
    const auto sch = rules(kind + ".sch");
    const auto uri = kind == "assert" ? "urn:dispatch" : "";
    CHECK(evaluate(sch, uri, fixture(kind + "-pass.xml")) == result::passed);
    CHECK(evaluate(sch, uri, fixture(kind + "-fail.xml")) == result::fired);
  }
}

TEST_CASE(
    "title, phase, active and diagnostic references are read as metadata") {
  const auto sch = rules("assert.sch");
  CHECK(sch.title == "Dispatch policy");
  REQUIRE(sch.phases.size() == 1);
  CHECK(sch.phases.front().id == "audit");
  CHECK(sch.phases.front().active_patterns ==
        std::vector<std::string>{"release"});
  const auto& pattern = sch.patterns.at(0);
  CHECK(pattern.id == "release");
  const auto& assertion = pattern.rules.at(0).checks.at(0);
  CHECK(assertion.message == "Parcel must be ready.");
  CHECK(assertion.diagnostics == "state");
}

TEST_CASE(
    "unsupported XPath and contexts cannot satisfy either assertion verdict") {
  auto sch = rules("unsupported.sch");
  for (const auto& file : {"report-pass.xml", "report-fail.xml"})
    CHECK(evaluate(sch, "", fixture(file)) == result::unsupported);
  sch = rules("report.sch");
  sch.patterns.at(0).rules.at(0).context = "parcel/item";
  CHECK(evaluate(sch, "", fixture("report-fail.xml")) == result::unsupported);
}
