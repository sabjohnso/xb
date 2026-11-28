#pragma once

// The values of the simple-type checker (internal header).
//
// A value is the result of the lexical mapping of a text.  Two values are
// compared in the value space of their primitive type.
//
// Laws of compare(a, b):
//   - It is partial: it returns "unordered" when the two values have no
//     order.  That is the case for values of different primitive types, for
//     NaN against a number, for a date with a zone against a date without
//     one within 14 hours, and for two durations that differ in some of the
//     four reference dates of XSD.
//   - compare(a, b) == equivalent holds exactly when a and b are the same
//     value.  compare(a, b) is the reverse of compare(b, a).
//   - Values of a type without an order (strings, booleans, binary data)
//     are only equivalent or unordered.

#include <xb/decimal.hpp>

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace xb::validation::detail {

  /// The primitive type of a value.  Types that XSD derives from a primitive
  /// type have the primitive type of their base.
  enum class primitive {
    string,
    any_uri,
    qname,
    notation,
    boolean,
    decimal,
    float32,
    float64,
    duration,
    date_time,
    time,
    date,
    g_year_month,
    g_year,
    g_month_day,
    g_day,
    g_month,
    hex_binary,
    base64_binary,
    list
  };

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

  struct value;

  using value_data = std::variant<std::string, bool, xb::decimal, double,
                                  temporal, duration_value>;

  struct value {
    primitive kind = primitive::string;
    value_data data;
    std::vector<value> items; // the items of a list value
  };

  /// The days since 1970-01-01 of a date of the proleptic Gregorian
  /// calendar.  The year 0 is the year 1 BC.
  std::int64_t
  days_from_civil(std::int64_t year, unsigned month, unsigned day);

  /// The number of days in a month of a year.
  unsigned
  days_in_month(std::int64_t year, unsigned month);

  std::partial_ordering
  compare(const value& a, const value& b);

  /// True when the primitive type of the value has an order.
  bool
  has_order(primitive kind);

} // namespace xb::validation::detail
