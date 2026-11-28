#pragma once

// The character ranges of the names of XML 1.0 (fifth edition), section 2.3
// (internal header).  One definition: xml_names.cpp checks names with them,
// and xsd_pattern.hpp translates the pattern classes \i and \c with them.
//
// Laws:
//   - Each table is sorted by `low` and its ranges do not overlap.
//   - in_ranges(name_start_ranges, c) is true exactly when c is a
//     NameStartChar; in_ranges(name_char_ranges, c) exactly when c is a
//     NameChar.  Both tables hold the colon.

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <span>

namespace xb::xml_name_ranges {

  /// The code points from `low` to `high`, both included.
  struct code_range {
    char32_t low;
    char32_t high;
  };

  /// NameStartChar.
  inline constexpr std::array<code_range, 16> name_start_ranges = {{
      {0x3A, 0x3A},
      {0x41, 0x5A},
      {0x5F, 0x5F},
      {0x61, 0x7A},
      {0xC0, 0xD6},
      {0xD8, 0xF6},
      {0xF8, 0x2FF},
      {0x370, 0x37D},
      {0x37F, 0x1FFF},
      {0x200C, 0x200D},
      {0x2070, 0x218F},
      {0x2C00, 0x2FEF},
      {0x3001, 0xD7FF},
      {0xF900, 0xFDCF},
      {0xFDF0, 0xFFFD},
      {0x10000, 0xEFFFF},
  }};

  /// NameChar: NameStartChar and "-", ".", the digits, U+00B7, U+0300 to
  /// U+036F and U+203F to U+2040.
  inline constexpr std::array<code_range, 18> name_char_ranges = {{
      {0x2D, 0x2E},
      {0x30, 0x3A},
      {0x41, 0x5A},
      {0x5F, 0x5F},
      {0x61, 0x7A},
      {0xB7, 0xB7},
      {0xC0, 0xD6},
      {0xD8, 0xF6},
      {0xF8, 0x37D},
      {0x37F, 0x1FFF},
      {0x200C, 0x200D},
      {0x203F, 0x2040},
      {0x2070, 0x218F},
      {0x2C00, 0x2FEF},
      {0x3001, 0xD7FF},
      {0xF900, 0xFDCF},
      {0xFDF0, 0xFFFD},
      {0x10000, 0xEFFFF},
  }};

  /// True when the ranges are sorted by `low`, each range has low <= high,
  /// and no two ranges overlap.  in_ranges() needs this.
  template <std::size_t N>
  constexpr bool
  sorted_without_overlap(const std::array<code_range, N>& ranges) {
    for (std::size_t i = 0; i < N; ++i) {
      if (ranges[i].low > ranges[i].high) return false;
      if (i > 0 && ranges[i - 1].high >= ranges[i].low) return false;
    }
    return true;
  }

  static_assert(sorted_without_overlap(name_start_ranges));
  static_assert(sorted_without_overlap(name_char_ranges));

  /// True when `c` is in one of the sorted `ranges`.
  inline bool
  in_ranges(std::span<const code_range> ranges, char32_t c) {
    const auto after = std::upper_bound(
        ranges.begin(), ranges.end(), c,
        [](char32_t value, const code_range& r) { return value < r.low; });
    return after != ranges.begin() && c <= std::prev(after)->high;
  }

} // namespace xb::xml_name_ranges
