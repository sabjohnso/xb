#include "catalog.hpp"

#include <xb/expat_reader.hpp>
#include <xb/qname.hpp>

#include <sstream>
#include <stdexcept>
#include <utility>

namespace xb::xsts {

  namespace {

    const std::string suite_ns =
        "http://www.w3.org/XML/2004/xml-schema-test-suite/";
    const std::string xlink_ns = "http://www.w3.org/1999/xlink";

    std::vector<std::filesystem::path>
    parse_test_set_refs(xml_reader& reader, const std::filesystem::path& base);
    test_set
    parse_test_set_element(xml_reader& reader,
                           const std::filesystem::path& base);
    test_group
    parse_group(xml_reader& reader, const std::filesystem::path& base);
    test_case
    parse_test(xml_reader& reader, test_kind kind,
               const std::filesystem::path& base);

    // -- Reader helpers -------------------------------------------------------

    bool
    is_suite_element(const xml_reader& reader, std::string_view local) {
      return reader.name().namespace_uri() == suite_ns &&
             reader.name().local_name() == local;
    }

    // Calls on_child for each child element of the element at the start tag
    // of which the reader is.  on_child can read the child to its end tag,
    // or not: the loop skips what it leaves.
    template <typename OnChild>
    void
    for_each_child(xml_reader& reader, OnChild&& on_child) {
      const auto depth = reader.depth();
      while (reader.read() &&
             !(reader.node_type() == xml_node_type::end_element &&
               reader.depth() == depth)) {
        if (reader.node_type() == xml_node_type::start_element &&
            reader.depth() == depth + 1)
          on_child();
      }
    }

    // Moves the reader to the start tag of the root element.
    void
    read_to_root(xml_reader& reader) {
      while (reader.read() &&
             reader.node_type() != xml_node_type::start_element) {}
    }

    std::string
    attribute(const xml_reader& reader, std::string_view local) {
      return std::string(reader.attribute_value(qname("", std::string(local))));
    }

    version_tokens
    version_of(const xml_reader& reader) {
      std::istringstream text(attribute(reader, "version"));
      version_tokens tokens;
      for (std::string token; text >> token;)
        tokens.push_back(token);
      return tokens;
    }

    std::filesystem::path
    href_of(const xml_reader& reader, const std::filesystem::path& base) {
      const auto href = reader.attribute_value(qname(xlink_ns, "href"));
      return (base / std::filesystem::path(href)).lexically_normal();
    }

    // -- The elements of the suite --------------------------------------------

    std::vector<std::filesystem::path>
    parse_test_set_refs(xml_reader& reader, const std::filesystem::path& base) {
      std::vector<std::filesystem::path> refs;
      for_each_child(reader, [&] {
        if (is_suite_element(reader, "testSetRef"))
          refs.push_back(href_of(reader, base));
      });
      return refs;
    }

    test_set
    parse_test_set_element(xml_reader& reader,
                           const std::filesystem::path& base) {
      test_set set;
      set.name = attribute(reader, "name");
      set.contributor = attribute(reader, "contributor");
      set.version = version_of(reader);
      for_each_child(reader, [&] {
        if (is_suite_element(reader, "testGroup"))
          set.groups.push_back(parse_group(reader, base));
      });
      return set;
    }

    test_group
    parse_group(xml_reader& reader, const std::filesystem::path& base) {
      test_group group;
      group.name = attribute(reader, "name");
      group.version = version_of(reader);
      for_each_child(reader, [&] {
        if (is_suite_element(reader, "schemaTest") && !group.schema_test) {
          group.schema_test = parse_test(reader, test_kind::schema, base);
        } else if (is_suite_element(reader, "schemaTest")) {
          throw std::runtime_error("the test group " + group.name +
                                   " has more than one schemaTest");
        } else if (is_suite_element(reader, "instanceTest")) {
          group.instance_tests.push_back(
              parse_test(reader, test_kind::instance, base));
        }
      });
      return group;
    }

    test_case
    parse_test(xml_reader& reader, test_kind kind,
               const std::filesystem::path& base) {
      test_case test;
      test.name = attribute(reader, "name");
      test.kind = kind;
      test.version = version_of(reader);
      for_each_child(reader, [&] {
        if (is_suite_element(reader, "schemaDocument") ||
            is_suite_element(reader, "instanceDocument")) {
          test.documents.push_back(href_of(reader, base));
        } else if (is_suite_element(reader, "expected")) {
          test.expected.push_back(
              {attribute(reader, "validity"), version_of(reader)});
        } else if (is_suite_element(reader, "current")) {
          test.status = attribute(reader, "status");
        }
      });
      return test;
    }

  } // namespace

  std::vector<std::filesystem::path>
  parse_suite(std::string_view xml, const std::filesystem::path& base) {
    expat_reader reader(xml);
    read_to_root(reader);
    return parse_test_set_refs(reader, base);
  }

  test_set
  parse_test_set(std::string_view xml, const std::filesystem::path& base) {
    expat_reader reader(xml);
    read_to_root(reader);
    return parse_test_set_element(reader, base);
  }

} // namespace xb::xsts
