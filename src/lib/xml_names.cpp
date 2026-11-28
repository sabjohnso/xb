// The rules for XML names (see xml_names.hpp).

#include "xml_names.hpp"

#include "xml_name_ranges.hpp"

namespace xb {

  namespace {

    // -- The characters of XML 1.0 (fifth edition)

    // NameStartChar, with the colon.
    bool
    is_name_start(char32_t c) {
      return xml_name_ranges::in_ranges(xml_name_ranges::name_start_ranges, c);
    }

    // NameChar.
    bool
    is_name_char(char32_t c) {
      return xml_name_ranges::in_ranges(xml_name_ranges::name_char_ranges, c);
    }

    // -- Names

    // True when each code point of `text` is a name character, and the first
    // one is a name start character when `first_is_start` is true.  The
    // text is not empty.  A colon is allowed only when `allow_colon` is true.
    bool
    is_name_like(std::string_view text, bool first_is_start, bool allow_colon) {
      if (text.empty()) { return false; }
      bool first = true;
      for (std::size_t at = 0; at < text.size();) {
        const decoded_code_point d = decode_utf8(text, at);
        const bool allowed_here = (first && first_is_start)
                                      ? is_name_start(d.code_point)
                                      : is_name_char(d.code_point);
        if (!allowed_here || (!allow_colon && d.code_point == ':')) {
          return false;
        }
        first = false;
        at += d.length;
      }
      return true;
    }

    // -- UTF-8

    bool
    is_continuation(std::string_view text, std::size_t at) {
      return at < text.size() &&
             (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80;
    }

    // The range of the second byte after `lead` (RFC 3629, section 4).  The
    // narrow ranges refuse the overlong forms (after E0 and F0), the
    // surrogates (after ED) and the code points above U+10FFFF (after F4).
    struct byte_range {
      unsigned char low;
      unsigned char high;
    };

    byte_range
    second_byte_range(unsigned char lead) {
      switch (lead) {
        case 0xE0:
          return {0xA0, 0xBF};
        case 0xED:
          return {0x80, 0x9F};
        case 0xF0:
          return {0x90, 0xBF};
        case 0xF4:
          return {0x80, 0x8F};
        default:
          return {0x80, 0xBF};
      }
    }

    bool
    second_byte_fits(std::string_view text, std::size_t at,
                     unsigned char lead) {
      const auto range = second_byte_range(lead);
      const auto byte = static_cast<unsigned char>(text[at + 1]);
      return byte >= range.low && byte <= range.high;
    }

  } // namespace

  // -- Public

  decoded_code_point
  decode_utf8(std::string_view text, std::size_t at) {
    const auto lead = static_cast<unsigned char>(text[at]);
    constexpr std::size_t not_a_lead = 99;
    const std::size_t more = lead < 0x80   ? 0
                             : lead < 0xC2 ? not_a_lead
                             : lead < 0xE0 ? 1
                             : lead < 0xF0 ? 2
                             : lead < 0xF5 ? 3
                                           : not_a_lead;
    if (more == 0) { return {lead, 1}; }
    if (more == not_a_lead) { return {invalid_code_point, 1}; }
    char32_t code = lead & (0x3F >> more);
    for (std::size_t i = 1; i <= more; ++i) {
      if (!is_continuation(text, at + i)) { return {invalid_code_point, 1}; }
      code = (code << 6) | (static_cast<unsigned char>(text[at + i]) & 0x3F);
    }
    if (second_byte_fits(text, at, lead)) {
      return {code, more + 1};
    } else {
      return {invalid_code_point, 1};
    }
  }

  bool
  is_xml_name(std::string_view text) {
    return is_name_like(text, true, true);
  }

  bool
  is_xml_nmtoken(std::string_view text) {
    return is_name_like(text, false, true);
  }

  bool
  is_ncname(std::string_view text) {
    return is_name_like(text, true, false);
  }

  std::optional<qname_parts>
  split_qname(std::string_view text) {
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) {
      return is_ncname(text) ? std::optional<qname_parts>(qname_parts{{}, text})
                             : std::nullopt;
    } else if (is_ncname(text.substr(0, colon)) &&
               is_ncname(text.substr(colon + 1))) {
      return qname_parts{text.substr(0, colon), text.substr(colon + 1)};
    } else {
      return std::nullopt;
    }
  }

  bool
  is_qname(std::string_view text) {
    return split_qname(text).has_value();
  }

} // namespace xb
