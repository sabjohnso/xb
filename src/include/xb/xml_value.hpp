#pragma once

#include <xb/date.hpp>
#include <xb/date_time.hpp>
#include <xb/day_time_duration.hpp>
#include <xb/decimal.hpp>
#include <xb/duration.hpp>
#include <xb/integer.hpp>
#include <xb/time.hpp>
#include <xb/year_month_duration.hpp>

#include <xb/qname.hpp>
#include <xb/value_namespaces.hpp>
#include <xb/whitespace_mode.hpp>
#include <xb/xml_reader.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xb {

  // XSD 1.1 Part 2 section 2.4.1.2. Only XML whitespace separates items.
  template <class List, class Parse>
  List
  parse_list(std::string_view text, Parse parse_item) {
    constexpr std::string_view separators = " \t\n\r";
    List values;
    auto start = text.find_first_not_of(separators);
    while (start != text.npos) {
      const auto end = text.find_first_of(separators, start);
      values.push_back(parse_item(text.substr(start, end - start)));
      start = text.find_first_not_of(separators, end);
    }
    return values;
  }

  template <class List, class Format>
  std::string
  format_list(const List& items, Format format_item) {
    std::string text;
    bool first = true;
    for (const auto& item : items) {
      if (!first) text += ' ';
      text += format_item(item);
      first = false;
    }
    return text;
  }

  // Parse XML text to C++ value
  template <typename T>
  T
  parse(std::string_view text);

  // Format C++ value to XML text
  std::string
  format(const std::string& value);
  std::string
  format(bool value);
  std::string
  format(int8_t value);
  std::string
  format(int16_t value);
  std::string
  format(int32_t value);
  std::string
  format(int64_t value);
  std::string
  format(uint8_t value);
  std::string
  format(uint16_t value);
  std::string
  format(uint32_t value);
  std::string
  format(uint64_t value);
  std::string
  format(float value);
  std::string
  format(double value);
  std::string
  format(const xb::integer& value);
  std::string
  format(const xb::decimal& value);
  std::string
  format(const xb::date& value);
  std::string
  format(const xb::time& value);
  std::string
  format(const xb::date_time& value);
  std::string
  format(const xb::duration& value);
  std::string
  format(const xb::year_month_duration& value);
  std::string
  format(const xb::day_time_duration& value);

  // List types (xsd:NMTOKENS, xsd:IDREFS, xsd:ENTITIES — space-delimited)
  std::string
  format(const std::vector<std::string>& value);

  // Binary data (xsd:base64Binary default encoding)
  std::string
  format(const std::vector<std::byte>& value);

  // Whitespace modes (per XSD type): see whitespace_mode.hpp.
  std::string
  apply_whitespace(std::string_view text, whitespace_mode mode);

  // Non-owning view of the bindings for a lexical value. Explicit content
  // uses the reader, while a value constraint uses the schema declaration.
  class qname_context {
    const xml_reader* reader_ = nullptr;
    const value_namespaces* declaration_ = nullptr;

  public:
    qname_context(const xml_reader& reader) : reader_(&reader) {}

    qname_context(const value_namespaces& ns) : declaration_(&ns) {}

    std::string_view
    namespace_uri_for_prefix(std::string_view prefix) const {
      return reader_ ? reader_->namespace_uri_for_prefix(prefix)
                     : (*declaration_)(prefix);
    }
  };

  // Parse a QName attribute value with namespace prefix resolution.
  // XSD 1.1 Part 2 section 3.3.18. Unprefixed QName values use the
  // default namespace, including when the value occurs in an attribute.
  qname
  parse_qname(std::string_view text, qname_context reader);

  // Hex binary parse/format
  std::vector<std::byte>
  parse_hex_binary(std::string_view text);
  std::string
  format_hex_binary(const std::vector<std::byte>& bytes);

  // Base64 binary parse/format
  std::vector<std::byte>
  parse_base64_binary(std::string_view text);
  std::string
  format_base64_binary(const std::vector<std::byte>& bytes);

} // namespace xb
