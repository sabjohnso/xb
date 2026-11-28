#pragma once

// The small helpers that the validation code in the library shares: the
// two namespace names, the text of a name in a message, and the XML white
// space rule.  One definition of each, so that a change reaches all users.

#include <xb/qname.hpp>

#include <string>
#include <string_view>

namespace xb::validation::detail {

  /// The namespace of XML Schema.
  inline const std::string xs_namespace = "http://www.w3.org/2001/XMLSchema";

  /// The namespace of the attributes xsi:type, xsi:nil and the others.
  inline const std::string xsi_namespace =
      "http://www.w3.org/2001/XMLSchema-instance";

  /// A name in a message: {uri}local, or local when there is no namespace.
  inline std::string
  describe(const qname& name) {
    return name.namespace_uri().empty()
               ? name.local_name()
               : '{' + name.namespace_uri() + '}' + name.local_name();
  }

  /// True for the four XML white space characters.
  inline bool
  is_white_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
  }

  /// `text` without the XML white space at its ends.
  inline std::string_view
  trimmed(std::string_view text) {
    while (!text.empty() && is_white_space(text.front())) {
      text.remove_prefix(1);
    }
    while (!text.empty() && is_white_space(text.back())) {
      text.remove_suffix(1);
    }
    return text;
  }

} // namespace xb::validation::detail
