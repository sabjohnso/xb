#pragma once

// The lexical rules of the built-in simple types (internal header).
//
// A rule reads a text that has already passed the whitespace rule of its
// type.  It returns the value, or a short reason in Simplified Technical
// English.
//
// Laws:
//   - parse_lexical(r, x) gives a value exactly when x is a lexical form of
//     the rule r.
//   - Two texts of the same rule that denote the same number, date, time,
//     duration, boolean or octets give values that compare as equivalent.
//   - A rule never throws.

#include "simple_type_value.hpp"

#include <xb/xml_value.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace xb::validation::detail {

  /// One lexical rule for each built-in type that is not a list type.
  enum class rule {
    any_simple,
    string,
    name,
    ncname,
    nmtoken,
    language,
    qname,
    notation,
    any_uri,
    boolean,
    decimal,
    integer,
    float32,
    float64,
    duration,
    day_time_duration,
    year_month_duration,
    date_time,
    date_time_stamp,
    time,
    date,
    g_year_month,
    g_year,
    g_month_day,
    g_day,
    g_month,
    hex_binary,
    base64_binary
  };

  /// The result of a lexical rule: a value, or a reason.
  struct parse_outcome {
    std::optional<value> parsed;
    std::string reason;
  };

  parse_outcome
  accepted(value v);

  parse_outcome
  rejected(std::string reason);

  /// Reads text with a rule.
  parse_outcome
  parse_lexical(rule r, std::string_view text);

  /// The primitive type of the values of a rule.
  primitive
  primitive_of(rule r);

  // -- Text rules (lexical_text.cpp)

  parse_outcome
  parse_text_rule(rule r, std::string_view text);

  /// The number of code points of a UTF-8 text.  A byte that is not part of
  /// a valid sequence counts as one code point.
  std::size_t
  code_point_count(std::string_view text);

  // -- Number rules (lexical_number.cpp)

  parse_outcome
  parse_number_rule(rule r, std::string_view text);

  /// The digits that the facets totalDigits and fractionDigits count, for the
  /// text of a valid decimal: the digits without the zeros at both ends.
  struct digit_counts {
    std::size_t total = 0;
    std::size_t fraction = 0;
  };

  digit_counts
  count_digits(std::string_view decimal_text);

  // -- Date, time and duration rules (lexical_temporal.cpp)

  parse_outcome
  parse_temporal_rule(rule r, std::string_view text);

  // -- The table of built-in types (builtin_types.cpp)

  struct builtin_type {
    std::string_view name;
    rule lexical = rule::any_simple;
    whitespace_mode whitespace = whitespace_mode::collapse;
    /// For a built-in list type (NMTOKENS, IDREFS, ENTITIES): the name of the
    /// item type.  Empty for the other types.
    std::string_view list_item;
    /// The range of an integer type: bounds in the lexical form of decimal.
    std::string_view min_inclusive;
    std::string_view max_inclusive;
  };

  /// Finds a built-in type by the local name.  Returns nullptr if there is
  /// none.
  const builtin_type*
  find_builtin_type(std::string_view local_name);

} // namespace xb::validation::detail
