#pragma once
#include <compare>
#include <cstdint>
#include <optional>

namespace xb::temporal_detail {
  /// A point on the time line of the proleptic Gregorian calendar: the
  /// seconds since 1970-01-01T00:00:00 and the nanoseconds of the second
  /// (0 to 999999999).
  struct instant {
    std::int64_t seconds = 0;
    std::int32_t nanoseconds = 0;
  };

  /// A date or time value: the local time, and the zone if the text has one.
  struct temporal {
    instant local;
    std::optional<std::int32_t> zone_minutes;
  };

  /// A duration value: a signed number of months, and a signed time span.
  /// The nanoseconds are 0 to 999999999.  They count forward from seconds.
  struct duration_value {
    std::int64_t months = 0;
    instant span;
  };

  /// The days since 1970-01-01 of a date of the proleptic Gregorian
  /// calendar.  The year 0 is the year 1 BC.
  std::int64_t
  days_from_civil(std::int64_t year, unsigned month, unsigned day);

  std::partial_ordering
  compare_temporals(const temporal&, const temporal&);
  std::partial_ordering
  compare_durations(const duration_value&, const duration_value&);
} // namespace xb::temporal_detail
