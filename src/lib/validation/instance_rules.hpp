#pragma once

// Rules that read the attributes of an element in a document before the
// content of the element is checked: the conditional type assignment, and
// the name in xsi:type.  The functions are pure.  The validator calls them.
//
// Laws:
//   - selected_type(e, x) is the type of the first alternative of e whose
//     test is true for the attributes of x.  Without such an alternative, it
//     is e.type.  (A test with = is true when x has the attribute and its
//     value is equal to the value of the test.  A test with != is true when
//     x has the attribute and its value is not equal.  cta_condition::holds
//     in cta_test.hpp is this definition.)
//   - resolve_type_name(x, text) gives the QName that text writes, with the
//     prefix bound by the namespaces of x.  White space around the text is
//     not part of the name.  It gives a problem (and no name) for a text
//     that is not a QName, and for a prefix that x does not bind.  A QName is
//     an NCName, or two NCNames with a colon between them (xml_names.hpp has
//     the one rule for an NCName, with the letters of Unicode).

#include "grammar_model.hpp"

#include <xb/xml_reader.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace xb::validation::detail {

  /// A name, or the reason why a text is not a name.
  struct resolved_name {
    std::optional<qname> name;
    std::string problem;
  };

  /// The value of the attribute `name` of the current element of `event`.
  std::optional<std::string_view>
  find_attribute(const xml_reader& event, const qname& name);

  /// The index of the type that the conditional type assignment of
  /// `element` selects for the current element of `event`.
  std::size_t
  selected_type(const element_rule& element, const xml_reader& event);

  /// The name that the QName text `text` writes in the current element of
  /// `event`.
  resolved_name
  resolve_type_name(const xml_reader& event, std::string_view text);

} // namespace xb::validation::detail
