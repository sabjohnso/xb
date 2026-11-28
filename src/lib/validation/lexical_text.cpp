// The lexical rules of the string-like built-in types: names, languages,
// QNames, URIs, booleans and binary data.

#include "lexical_rules.hpp"

#include "../xml_names.hpp"

#include <algorithm>
#include <cstdint>

namespace xb::validation::detail {

  namespace {

    // -- Languages

    bool
    is_ascii_letter(char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    bool
    is_ascii_digit(char c) {
      return c >= '0' && c <= '9';
    }

    // [a-zA-Z]{1,8}(-[a-zA-Z0-9]{1,8})*
    bool
    is_language(std::string_view text) {
      std::size_t part_start = 0;
      bool first_part = true;
      while (part_start <= text.size()) {
        std::size_t part_end = text.find('-', part_start);
        if (part_end == std::string_view::npos) { part_end = text.size(); }
        const auto part = text.substr(part_start, part_end - part_start);
        if (part.empty() || part.size() > 8) { return false; }
        for (char c : part) {
          if (!(is_ascii_letter(c) || (!first_part && is_ascii_digit(c)))) {
            return false;
          }
        }
        first_part = false;
        part_start = part_end + 1;
      }
      return true;
    }

    // -- URIs

    int
    hex_value(char c) {
      if (c >= '0' && c <= '9') { return c - '0'; }
      if (c >= 'a' && c <= 'f') { return c - 'a' + 10; }
      if (c >= 'A' && c <= 'F') { return c - 'A' + 10; }
      return -1;
    }

    bool
    is_hex_digit(char c) {
      return hex_value(c) >= 0;
    }

    // In XSD 1.1, the lexical space of anyURI is each string of XML
    // characters: a percent sign needs no escape, and a space is allowed.
    // The only characters that XML does not allow here are the control
    // characters other than the tab, the line feed and the carriage return.
    bool
    is_any_uri(std::string_view text) {
      return std::ranges::all_of(text, [](char c) {
        const auto code = static_cast<unsigned char>(c);
        return code >= 0x20 || code == '\t' || code == '\n' || code == '\r';
      });
    }

    // -- Binary data

    bool
    all_hex_digits(std::string_view text) {
      return std::ranges::all_of(text, is_hex_digit);
    }

    int
    hex_digit_value(char c) {
      return c <= '9' ? c - '0' : (c <= 'F' ? c - 'A' + 10 : c - 'a' + 10);
    }

    // The octets of a text of an even number of hexadecimal digits.
    std::string
    hex_octets(std::string_view text) {
      std::string out;
      out.reserve(text.size() / 2);
      for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        out += static_cast<char>(hex_digit_value(text[i]) * 16 +
                                 hex_digit_value(text[i + 1]));
      }
      return out;
    }

    constexpr std::string_view base64_alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    // After the third character of a group with two padding characters, the
    // second character holds only four bits.
    bool
    is_padded_twice_ok(char before) {
      return std::string_view("AQgw").find(before) != std::string_view::npos;
    }

    bool
    is_padded_once_ok(char before) {
      return std::string_view("AEIMQUYcgkosw048").find(before) !=
             std::string_view::npos;
    }

    // The text without the spaces that XSD allows between the characters.
    std::string
    without_spaces(std::string_view text) {
      std::string out;
      out.reserve(text.size());
      for (char c : text) {
        if (c != ' ') { out += c; }
      }
      return out;
    }

    bool
    is_base64_body(std::string_view compact) {
      std::size_t padding = 0;
      while (padding < compact.size() &&
             compact[compact.size() - 1 - padding] == '=') {
        ++padding;
      }
      const auto body = compact.substr(0, compact.size() - padding);
      for (char c : body) {
        if (base64_alphabet.find(c) == std::string_view::npos) { return false; }
      }
      if (compact.size() % 4 != 0 || padding > 2) { return false; }
      if (padding == 2) { return is_padded_twice_ok(body.back()); }
      if (padding == 1) { return is_padded_once_ok(body.back()); }
      return true;
    }

    // The octets of a text that passed is_base64_body.
    std::string
    base64_octets(std::string_view compact) {
      std::string out;
      out.reserve(compact.size() / 4 * 3);
      unsigned buffer = 0;
      unsigned bits = 0;
      for (std::size_t i = 0; i < compact.size() && compact[i] != '='; ++i) {
        buffer = (buffer << 6) |
                 static_cast<unsigned>(base64_alphabet.find(compact[i]));
        bits += 6;
        if (bits >= 8) {
          bits -= 8;
          out += static_cast<char>((buffer >> bits) & 0xFFu);
          buffer &= (1u << bits) - 1;
        }
      }
      return out;
    }

    // -- One function for each rule

    parse_outcome
    string_value(primitive kind, std::string_view text) {
      return accepted(value{kind, std::string(text), {}});
    }

    parse_outcome
    parse_boolean(std::string_view text) {
      if (text == "true" || text == "1") {
        return accepted(value{primitive::boolean, true, {}});
      } else if (text == "false" || text == "0") {
        return accepted(value{primitive::boolean, false, {}});
      } else {
        return rejected("The text is not true, false, 1 or 0.");
      }
    }

    parse_outcome
    parse_hex_binary_text(std::string_view text) {
      if (text.size() % 2 == 0 && all_hex_digits(text)) {
        return accepted(value{primitive::hex_binary, hex_octets(text), {}});
      } else if (text.size() % 2 != 0) {
        return rejected("The hexadecimal text has an odd number of digits.");
      } else {
        return rejected("The text has a character that is not a hexadecimal "
                        "digit.");
      }
    }

    parse_outcome
    parse_base64_binary_text(std::string_view text) {
      const std::string compact = without_spaces(text);
      if (is_base64_body(compact)) {
        return accepted(
            value{primitive::base64_binary, base64_octets(compact), {}});
      } else {
        return rejected("The text is not a valid base64 encoding.");
      }
    }

    parse_outcome
    parse_name_rule(rule r, std::string_view text) {
      const bool is_valid = r == rule::name     ? is_xml_name(text)
                            : r == rule::ncname ? is_ncname(text)
                                                : is_xml_nmtoken(text);
      if (is_valid) {
        return string_value(primitive::string, text);
      } else if (r == rule::name) {
        return rejected("The text is not a valid XML name.");
      } else if (r == rule::ncname) {
        return rejected("The text is not a valid XML name without a colon.");
      } else {
        return rejected("The text is not a valid XML name token.");
      }
    }

    parse_outcome
    parse_qname_rule(rule r, std::string_view text) {
      if (is_qname(text)) {
        return string_value(primitive_of(r), text);
      } else {
        return rejected("The text is not a valid qualified name.");
      }
    }

  } // namespace

  // -- Public

  parse_outcome
  parse_text_rule(rule r, std::string_view text) {
    switch (r) {
      case rule::name:
      case rule::ncname:
      case rule::nmtoken:
        return parse_name_rule(r, text);
      case rule::language:
        return is_language(text)
                   ? string_value(primitive::string, text)
                   : rejected("The text is not a valid language code.");
      case rule::qname:
      case rule::notation:
        return parse_qname_rule(r, text);
      case rule::any_uri:
        return is_any_uri(text)
                   ? string_value(primitive::any_uri, text)
                   : rejected("The text has a character that XML does not "
                              "allow.");
      case rule::boolean:
        return parse_boolean(text);
      case rule::hex_binary:
        return parse_hex_binary_text(text);
      case rule::base64_binary:
        return parse_base64_binary_text(text);
      default:
        return string_value(primitive::string, text);
    }
  }

  std::size_t
  code_point_count(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t at = 0; at < text.size();
         at += decode_utf8(text, at).length) {
      ++count;
    }
    return count;
  }

} // namespace xb::validation::detail
