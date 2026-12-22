#pragma once

namespace xb {
  /// XSD derivation exclusions, after applying any schema default.
  struct derivation_controls {
    bool extension = false;
    bool restriction = false;
    bool substitution = false;
    bool list = false;
    bool union_type = false;

    bool
    operator==(const derivation_controls&) const = default;
  };
} // namespace xb
