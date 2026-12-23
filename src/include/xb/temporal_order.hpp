#pragma once

#include <compare>

namespace xb {
  class date;
  class time;
  class date_time;
  class duration;

  /// XSD value-space order. An unknown timezone or a calendar month
  /// compared with a fixed day count can make the order indeterminate.
  std::partial_ordering
  compare_temporal(const date&, const date&);
  std::partial_ordering
  compare_temporal(const time&, const time&);
  std::partial_ordering
  compare_temporal(const date_time&, const date_time&);
  std::partial_ordering
  compare_temporal(const duration&, const duration&);
} // namespace xb
