#pragma once
/// @file
/// The verdict of a schema processor on one test of the W3C XML Schema Test
/// Suite (XSTS).
///
/// Laws (unit/verdict_test.cpp checks them):
///   - verdict_from_string(to_string(v)) == v for each verdict v.
///   - verdict_from_string gives std::nullopt for each other text.

#include <optional>
#include <string_view>

namespace xb::xsts {

  /// valid and invalid are the two results that the suite records.
  /// not_checked is a result only of the processor: it could not do the
  /// check (for example, a file that it cannot read, or a schema that did
  /// not load for an instance test).
  enum class verdict { valid, invalid, not_checked };

  constexpr std::string_view
  to_string(verdict v) {
    switch (v) {
      case verdict::valid:
        return "valid";
      case verdict::invalid:
        return "invalid";
      case verdict::not_checked:
        return "not_checked";
    }
    return "not_checked";
  }

  constexpr std::optional<verdict>
  verdict_from_string(std::string_view text) {
    if (text == to_string(verdict::valid)) {
      return verdict::valid;
    } else if (text == to_string(verdict::invalid)) {
      return verdict::invalid;
    } else if (text == to_string(verdict::not_checked)) {
      return verdict::not_checked;
    } else {
      return std::nullopt;
    }
  }

} // namespace xb::xsts
