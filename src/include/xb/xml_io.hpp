#pragma once

#include <xb/any_element.hpp>
#include <xb/xml_reader.hpp>
#include <xb/xml_value.hpp>
#include <xb/xml_writer.hpp>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace xb {

  // Read text content of current element (advances past end_element)
  std::string
  read_text(xml_reader& reader);

  // Empty text and the absence of character or element children differ.
  std::optional<std::string>
  element_text(xml_reader& reader);

  template <class Parse>
  auto
  read_value_or_default(xml_reader& reader, std::string_view fallback,
                        const value_namespaces& bindings, Parse parse) {
    if (auto text = element_text(reader))
      return parse(*text, qname_context(reader));
    else
      return parse(fallback, qname_context(bindings));
  }

  // A value constraint applies only when the element has no text or children.
  std::string
  read_text_or_default(xml_reader& reader, std::string_view fallback);

  qname
  read_qname_or_default(xml_reader& reader, const qname& fallback);

  // A nil element can still have attributes (XSD 1.1 Part 1, 3.3.4.3).
  struct nil_value {
    std::vector<any_attribute> attributes;
    bool
    operator==(const nil_value&) const = default;
  };

  std::optional<nil_value>
  read_nil(xml_reader& reader);
  void
  write_nil(xml_writer& writer, const qname& name, const nil_value& nil);

  template <class T>
  using nillable = std::variant<nil_value, T>;

  template <class T, class Read>
  nillable<T>
  read_nillable(xml_reader& reader, Read read) {
    if (auto nil = read_nil(reader)) return std::move(*nil);
    return read();
  }

  // anyType is an opaque subtree including its outer element. Values of text
  // and attributes are lexical strings, with no xsi:type interpretation.
  any_element
  read_any_element(xml_reader& reader, const qname& expected);
  void
  write_any_element(xml_writer& writer, const qname& expected,
                    const any_element& value);

  // Read a simple-typed element: read_text + parse<T>
  template <typename T>
  T
  read_simple(xml_reader& reader) {
    return parse<T>(read_text(reader));
  }

  // Write a simple-typed element: start_element + characters + end_element
  template <typename T>
  void
  write_simple(xml_writer& writer, const qname& name, const T& value) {
    writer.start_element(name);
    writer.characters(format(value));
    writer.end_element();
  }

  // Skip current element and all children
  void
  skip_element(xml_reader& reader);

} // namespace xb
