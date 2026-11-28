// Feature test: generated code and the form of local elements and
// attributes (issue 13).
//
// XSD 1.1 section 3.3.2: a local element is in the target namespace only
// when elementFormDefault (or its own form attribute) is "qualified".  The
// default is "unqualified".  The same rule holds for a local attribute with
// attributeFormDefault.  This test has three schemas with the same shape:
//   - validation/forms_unqualified.xsd, without a form default (the
//     namespace vform);
//   - validation/forms_qualified.xsd, with elementFormDefault="qualified"
//     (the namespace vformq);
//   - validation/forms_mixed.xsd, with attributeFormDefault="qualified" and
//     form attributes on single declarations (the namespace vformm).
// CMake generates C++ from the three schemas.
//
// Laws, for each schema and for each random value:
//   - Names.  The names of the elements and of the attributes in the
//     document that the generated write_ function writes are the names that
//     the schema gives.  The global root element is in the target namespace.
//   - Round trip.  The generated read_ function reads back the value that the
//     write_ function wrote.  This holds with a plain reader and with a
//     validating_reader that reports no error.
//   - Agreement.  The generated reader and the validator agree on the names:
//     a document with each child in the wrong form gives a validation error,
//     and the generated reader does not find the children.

#include "validation/validation_test_support.hpp"
#include "vform.hpp"  // generated from forms_unqualified.xsd
#include "vformm.hpp" // generated from forms_mixed.xsd
#include "vformq.hpp" // generated from forms_qualified.xsd

#include <xb/expat_reader.hpp>
#include <xb/ostream_writer.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validation_error.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <cstddef>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace {

  namespace val = xb::validation;

  // -- What differs between the schemas --------------------------------------

  // elem_ns and attr_ns give the namespace of a local element or attribute.
  // wrong_form_document is a fixed document with each child in the wrong form.
  struct unqualified_forms {
    using parcel = vform::parcel;
    static constexpr const char* schema_file = "forms_unqualified.xsd";
    static constexpr const char* target_ns = "http://example.com/vform";

    static std::string
    elem_ns(std::string_view) {
      return "";
    }

    static std::string
    attr_ns(std::string_view) {
      return "";
    }

    static void
    write(const parcel& value, xb::xml_writer& writer) {
      vform::write_parcel(value, writer);
    }

    static parcel
    read(xb::xml_reader& reader) {
      return vform::read_parcel(reader);
    }

    // The default namespace puts the children into the target namespace.
    static std::string
    wrong_form_document() {
      return "<parcel xmlns=\"http://example.com/vform\" ref=\"r1\">"
             "<label>box</label><weight>12</weight>"
             "<to><city>Oslo</city></to></parcel>";
    }
  };

  struct qualified_forms {
    using parcel = vformq::parcel;
    static constexpr const char* schema_file = "forms_qualified.xsd";
    static constexpr const char* target_ns = "http://example.com/vformq";

    static std::string
    elem_ns(std::string_view) {
      return target_ns;
    }

    static std::string
    attr_ns(std::string_view) {
      return "";
    }

    static void
    write(const parcel& value, xb::xml_writer& writer) {
      vformq::write_parcel(value, writer);
    }

    static parcel
    read(xb::xml_reader& reader) {
      return vformq::read_parcel(reader);
    }

    // No default namespace: the children are in no namespace.
    static std::string
    wrong_form_document() {
      return "<f:parcel xmlns:f=\"http://example.com/vformq\" xmlns=\"\" "
             "ref=\"r1\"><label>box</label><weight>12</weight>"
             "<to><city>Oslo</city></to></f:parcel>";
    }
  };

  struct mixed_forms {
    using parcel = vformm::parcel;
    static constexpr const char* schema_file = "forms_mixed.xsd";
    static constexpr const char* target_ns = "http://example.com/vformm";

    // weight, to and city have form="qualified".
    static std::string
    elem_ns(std::string_view local) {
      const bool qualified =
          local == "weight" || local == "to" || local == "city";
      return qualified ? target_ns : "";
    }

    // The attribute code has form="unqualified".
    static std::string
    attr_ns(std::string_view local) {
      return local == "code" ? "" : target_ns;
    }

    static void
    write(const parcel& value, xb::xml_writer& writer) {
      vformm::write_parcel(value, writer);
    }

    static parcel
    read(xb::xml_reader& reader) {
      return vformm::read_parcel(reader);
    }

    // Each child is in the form that the schema does not give.
    static std::string
    wrong_form_document() {
      return "<f:parcel xmlns:f=\"http://example.com/vformm\" f:ref=\"r1\">"
             "<f:label>box</f:label><weight>12</weight>"
             "<to><city>Oslo</city></to></f:parcel>";
    }
  };

  // -- Grammar
  // -----------------------------------------------------------------

  template <typename Forms>
  const val::grammar&
  grammar_of() {
    static const val::grammar g = xb_test::compile_grammar(Forms::schema_file);
    return g;
  }

  // -- Documents -------------------------------------------------------------

  // The root element has the prefix "f".  So a child that the writer writes
  // without a prefix stays in no namespace.
  template <typename Forms>
  std::string
  write_document(const typename Forms::parcel& value) {
    std::ostringstream os;
    {
      xb::ostream_writer writer(os);
      writer.start_element(xb::qname{Forms::target_ns, "parcel"});
      writer.namespace_declaration("f", Forms::target_ns);
      Forms::write(value, writer);
      writer.end_element();
    }
    return os.str();
  }

  // The generated function reads the element that the reader shows.  The
  // callable moves the reader to the root element first.
  template <typename Forms>
  typename Forms::parcel
  read_root(xb::xml_reader& reader) {
    reader.read();
    return Forms::read(reader);
  }

  template <typename Forms>
  typename Forms::parcel
  read_plain(const std::string& xml) {
    return xb_test::read_plain(xml, read_root<Forms>);
  }

  template <typename Forms>
  xb_test::validated_read<typename Forms::parcel>
  read_validating(const std::string& xml) {
    return xb_test::read_collecting(grammar_of<Forms>(), xml, read_root<Forms>);
  }

  // Move each element, except the root, to the other form: add the prefix
  // "f:" to a name without it, and remove the prefix from a name with it.
  std::string
  flip_child_forms(const std::string& xml) {
    const std::string_view root = "f:parcel";
    std::string out;
    std::size_t i = 0;
    while (i < xml.size()) {
      if (xml[i] == '<') {
        out += xml[i++];
        if (i < xml.size() && xml[i] == '/') { out += xml[i++]; }
        if (xml.compare(i, root.size(), root) == 0) {
          // the root keeps its name
        } else if (xml.compare(i, 2, "f:") == 0) {
          i += 2;
        } else {
          out += "f:";
        }
      } else {
        out += xml[i++];
      }
    }
    return out;
  }

  // The names of all elements and attributes of a document, as the parser
  // of namespaces reports them.
  std::set<xb::qname>
  element_names(const std::string& xml) {
    std::set<xb::qname> names;
    xb::expat_reader reader(xml);
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::start_element) {
        names.insert(reader.name());
      }
    }
    return names;
  }

  std::set<xb::qname>
  attribute_names(const std::string& xml) {
    std::set<xb::qname> names;
    xb::expat_reader reader(xml);
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::start_element) {
        for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
          names.insert(reader.attribute_name(i));
        }
      }
    }
    return names;
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

  // The names that the schema gives for the document of a value.
  template <typename Forms>
  std::set<xb::qname>
  expected_elements(const typename Forms::parcel& value) {
    std::set<xb::qname> names{xb::qname{Forms::target_ns, "parcel"}};
    auto add = [&](const char* local) {
      names.insert(xb::qname{Forms::elem_ns(local), local});
    };
    for (const char* local : {"label", "weight", "to", "city"}) {
      add(local);
    }
    if (!value.tag.empty()) { add("tag"); }
    if (value.to.zip) { add("zip"); }
    return names;
  }

  template <typename Forms>
  std::set<xb::qname>
  expected_attributes(const typename Forms::parcel& value) {
    std::set<xb::qname> names{xb::qname{Forms::attr_ns("ref"), "ref"}};
    if constexpr (requires { value.code; }) {
      if (value.code) {
        names.insert(xb::qname{Forms::attr_ns("code"), "code"});
      }
    }
    return names;
  }

  // The prefix of a name in the text of a document.
  template <typename Forms>
  std::string
  element_prefix(const char* local) {
    return Forms::elem_ns(local).empty() ? "" : "f:";
  }

  template <typename Forms>
  std::string
  attribute_prefix(const char* local) {
    return Forms::attr_ns(local).empty() ? "" : "f:";
  }

  // -- Random values ---------------------------------------------------------

  template <typename Address>
  Address
  any_address() {
    Address result;
    result.city = *xb_test::element_text();
    if (*rc::gen::arbitrary<bool>()) {
      result.zip = *rc::gen::arbitrary<int32_t>();
    }
    return result;
  }

  template <typename Forms>
  typename Forms::parcel
  any_parcel() {
    typename Forms::parcel result;
    result.label = *xb_test::element_text();
    result.weight = *rc::gen::arbitrary<int32_t>();
    const auto tag_count = *rc::gen::inRange<std::size_t>(0, 4);
    for (std::size_t i = 0; i < tag_count; ++i) {
      result.tag.push_back(*xb_test::element_text());
    }
    result.to = any_address<decltype(result.to)>();
    result.ref = *xb_test::attribute_text();
    if constexpr (requires { result.code; }) {
      if (*rc::gen::arbitrary<bool>()) {
        // The generated reader takes an empty optional attribute as absent
        // (a known defect outside issue 13), so the value is not empty.
        result.code = *rc::gen::nonEmpty(xb_test::attribute_text());
      }
    }
    return result;
  }

  template <typename Parcel>
  Parcel
  sample_parcel() {
    Parcel result;
    result.label = "box";
    result.weight = 12;
    result.tag = {"fragile"};
    result.to.city = "Oslo";
    result.to.zip = 150;
    result.ref = "r1";
    if constexpr (requires { result.code; }) { result.code = "c1"; }
    return result;
  }

  // -- The checks, one set for each schema ----------------------------------

  template <typename Forms>
  void
  check_names_in_text() {
    const auto value = sample_parcel<typename Forms::parcel>();
    const auto xml = write_document<Forms>(value);
    INFO(xml);

    CHECK(contains(xml, "<f:parcel "));
    for (const char* local : {"label", "weight", "tag", "to", "city"}) {
      INFO(local);
      CHECK(contains(xml, "<" + element_prefix<Forms>(local) + local + ">"));
    }
    CHECK(contains(xml, " " + attribute_prefix<Forms>("ref") + "ref=\"r1\""));
    if constexpr (requires { value.code; }) {
      CHECK(contains(xml, " code=\"c1\""));
    }
  }

  template <typename Forms>
  void
  check_names_after_parsing() {
    const auto value = sample_parcel<typename Forms::parcel>();
    const auto xml = write_document<Forms>(value);

    CHECK(element_names(xml) == expected_elements<Forms>(value));
    CHECK(attribute_names(xml) == expected_attributes<Forms>(value));
  }

  template <typename Forms>
  void
  check_names_law() {
    CHECK(rc::check("names of the written document", [] {
      const auto value = any_parcel<Forms>();
      const auto xml = write_document<Forms>(value);

      RC_ASSERT(element_names(xml) == expected_elements<Forms>(value));
      RC_ASSERT(attribute_names(xml) == expected_attributes<Forms>(value));
    }));
  }

  template <typename Forms>
  void
  check_reads_back() {
    const auto value = sample_parcel<typename Forms::parcel>();
    const auto xml = write_document<Forms>(value);

    CHECK(read_plain<Forms>(xml) == value);

    const auto validated = read_validating<Forms>(xml);
    CHECK(validated.errors.empty());
    CHECK(validated.value == value);
  }

  template <typename Forms>
  void
  check_round_trip_law() {
    CHECK(rc::check("write, validate, read", [] {
      const auto value = any_parcel<Forms>();
      const auto xml = write_document<Forms>(value);

      const auto validated = read_validating<Forms>(xml);

      RC_ASSERT(validated.errors.empty());
      RC_ASSERT(validated.value == value);
      RC_ASSERT(read_plain<Forms>(xml) == value);
    }));
  }

  template <typename Forms>
  void
  check_reader_and_validator_agree() {
    const auto xml = Forms::wrong_form_document();
    INFO(xml);

    const auto result = read_validating<Forms>(xml);

    CHECK(!result.errors.empty());
    CHECK(result.value.label.empty()); // the reader does not find the children
    CHECK(result.value.weight == 0);
  }

  template <typename Forms>
  void
  check_agreement_law() {
    CHECK(rc::check("children in the wrong form", [] {
      const auto xml =
          flip_child_forms(write_document<Forms>(any_parcel<Forms>()));

      const auto result = read_validating<Forms>(xml);

      RC_ASSERT(!result.errors.empty());
      RC_ASSERT(result.value.label.empty());
      RC_ASSERT(result.value.weight == 0);
      RC_ASSERT(result.value.tag.empty());
    }));
  }

} // namespace

// -- Unqualified local elements (no elementFormDefault) ----------------------

TEST_CASE("unqualified schema: the writer puts local elements in no namespace",
          "[generated][forms][unqualified]") {
  check_names_in_text<unqualified_forms>();
  check_names_after_parsing<unqualified_forms>();
}

TEST_CASE("law: unqualified schema, the names of random parcels",
          "[generated][forms][unqualified][law]") {
  check_names_law<unqualified_forms>();
}

TEST_CASE("unqualified schema: the value reads back, with and without the "
          "validator",
          "[generated][forms][unqualified]") {
  check_reads_back<unqualified_forms>();
}

TEST_CASE("law: unqualified schema, random parcels round trip with validation",
          "[generated][forms][unqualified][law]") {
  check_round_trip_law<unqualified_forms>();
}

TEST_CASE("unqualified schema: reader and validator agree on the names",
          "[generated][forms][unqualified]") {
  check_reader_and_validator_agree<unqualified_forms>();
}

TEST_CASE("law: unqualified schema, reader and validator agree for random "
          "parcels",
          "[generated][forms][unqualified][law]") {
  check_agreement_law<unqualified_forms>();
}

// -- Qualified local elements (elementFormDefault="qualified") --------------

TEST_CASE("qualified schema: the writer puts local elements in the target "
          "namespace",
          "[generated][forms][qualified]") {
  check_names_in_text<qualified_forms>();
  check_names_after_parsing<qualified_forms>();
}

TEST_CASE("law: qualified schema, the names of random parcels",
          "[generated][forms][qualified][law]") {
  check_names_law<qualified_forms>();
}

TEST_CASE("qualified schema: the value reads back, with and without the "
          "validator",
          "[generated][forms][qualified]") {
  check_reads_back<qualified_forms>();
}

TEST_CASE("law: qualified schema, random parcels round trip with validation",
          "[generated][forms][qualified][law]") {
  check_round_trip_law<qualified_forms>();
}

TEST_CASE("qualified schema: reader and validator agree on the names",
          "[generated][forms][qualified]") {
  check_reader_and_validator_agree<qualified_forms>();
}

TEST_CASE("law: qualified schema, reader and validator agree for random "
          "parcels",
          "[generated][forms][qualified][law]") {
  check_agreement_law<qualified_forms>();
}

// -- Qualified attributes and form attributes (forms_mixed.xsd) -------------

TEST_CASE("mixed schema: the writer follows attributeFormDefault and the form "
          "attributes",
          "[generated][forms][mixed]") {
  check_names_in_text<mixed_forms>();
  check_names_after_parsing<mixed_forms>();
}

TEST_CASE("law: mixed schema, the names of random parcels",
          "[generated][forms][mixed][law]") {
  check_names_law<mixed_forms>();
}

TEST_CASE("mixed schema: the value reads back, with and without the validator",
          "[generated][forms][mixed]") {
  check_reads_back<mixed_forms>();
}

TEST_CASE("law: mixed schema, random parcels round trip with validation",
          "[generated][forms][mixed][law]") {
  check_round_trip_law<mixed_forms>();
}

TEST_CASE("mixed schema: reader and validator agree on the names",
          "[generated][forms][mixed]") {
  check_reader_and_validator_agree<mixed_forms>();
}

TEST_CASE("law: mixed schema, reader and validator agree for random parcels",
          "[generated][forms][mixed][law]") {
  check_agreement_law<mixed_forms>();
}
