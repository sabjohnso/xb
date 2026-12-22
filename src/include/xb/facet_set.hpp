#pragma once
#include <xb/value_namespaces.hpp>

// The facets of one restriction step of a simple type.
//
// Laws (XSD 1.1 Part 2, 4.3.4.3 and 4.3.6):
//   - The patterns of one step are alternatives: a value is valid when it
//     matches at least one of them.  An empty list has no pattern facet.
//   - The patterns of different steps are conjunctive: the value must
//     satisfy the patterns of every step.  (Each step has its own
//     facet_set, so this law is a law of the type chain.)
//   - A whitespace facet can keep or strengthen the whitespace rule of the
//     base type.  It never weakens the rule.

#include <xb/whitespace_mode.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace xb {

  enum class timezone_rule { optional, required, prohibited };

  struct facet_set {
    std::vector<std::string> enumeration;
    std::vector<std::string> patterns;
    std::optional<std::string> min_inclusive;
    std::optional<std::string> max_inclusive;
    std::optional<std::string> min_exclusive;
    std::optional<std::string> max_exclusive;
    std::optional<std::size_t> length;
    std::optional<std::size_t> min_length;
    std::optional<std::size_t> max_length;
    std::optional<std::size_t> total_digits;
    std::optional<std::size_t> fraction_digits;
    std::optional<whitespace_mode> whitespace;
    std::optional<timezone_rule> explicit_timezone;
    std::vector<value_namespaces> enumeration_namespaces = {};

    bool
    operator==(const facet_set&) const = default;
  };

} // namespace xb
