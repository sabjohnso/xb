#pragma once

// The rules for XML names that the library shares (internal header).  One
// definition of each, so that a change reaches all users: the type checkers
// of the validator, the test of a type alternative, the names in xsi:type,
// and the lexer of the RELAX NG compact syntax.  The definitions are in
// xml_names.cpp.

#include <cstddef>
#include <optional>
#include <string_view>

namespace xb {

  /// One code point that was read from UTF-8 text, and the number of bytes
  /// that it uses.
  struct decoded_code_point {
    char32_t code_point;
    std::size_t length;
  };

  /// The code point that starts at the byte `at` of `text`.  `at` must be
  /// less than the size of `text`.  A byte that does not start a valid UTF-8
  /// sequence (RFC 3629) gives invalid_code_point and the length 1: a lone
  /// continuation byte, a lead of more than 4 bytes, a sequence that stops
  /// early, an overlong form, a surrogate, or a code point above U+10FFFF.
  decoded_code_point
  decode_utf8(std::string_view text, std::size_t at);

  /// The code point that decode_utf8() gives for a byte that is not valid.
  constexpr char32_t invalid_code_point = 0xFFFFFFFF;

  /// True when `text` is a Name of XML 1.0 (fifth edition).  The text is
  /// UTF-8.  A colon is a name character.
  ///
  /// Laws:
  ///   - is_xml_name("") is false.
  ///   - is_xml_name(x) is true exactly when the first code point of x is a
  ///     NameStartChar and each other code point is a NameChar.
  bool
  is_xml_name(std::string_view text);

  /// True when `text` is an Nmtoken of XML 1.0 (fifth edition): one or more
  /// NameChar.  The text is UTF-8.  Is false for "".
  bool
  is_xml_nmtoken(std::string_view text);

  /// True when `text` is an NCName of XML Namespaces: a name of XML 1.0
  /// (fifth edition) without a colon.  The text is UTF-8.  The name can have
  /// non-ASCII letters, for example "gr\xC3\xB6\xC3\x9F" "e".
  ///
  /// Laws:
  ///   - is_ncname("") is false.
  ///   - is_ncname(x) is false when x holds a colon.
  ///   - A name start character is a letter, "_", or a non-ASCII name
  ///     start character.  A digit, "-" or "." is not a start character.
  ///   - Text that is not valid UTF-8 is not an NCName.
  bool
  is_ncname(std::string_view text);

  /// The parts of a QName of XML Namespaces.  The views point into the text
  /// that was split.
  struct qname_parts {
    /// No value when the QName has no colon.
    std::optional<std::string_view> prefix;
    std::string_view local;
  };

  /// The parts of `text` when `text` is a QName: an NCName, or two NCName
  /// with one colon between them.  No value for any other text.  This is
  /// the one place that has the rule.
  ///
  /// Laws:
  ///   - A text with no colon is a QName exactly when it is an NCName.  The
  ///     prefix has no value.
  ///   - A text with one colon is a QName exactly when both parts are
  ///     NCName.  The prefix is the part before the colon.
  ///   - A text with two or more colons is not a QName.
  std::optional<qname_parts>
  split_qname(std::string_view text);

  /// True when split_qname(text) has a value.
  bool
  is_qname(std::string_view text);

} // namespace xb
