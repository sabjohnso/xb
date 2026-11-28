#include "simple_type_value.hpp"

#include <array>
#include <cmath>
#include <tuple>

namespace xb::validation::detail {

  namespace {

    constexpr std::int64_t seconds_per_day = 86400;
    constexpr std::int64_t zone_limit_seconds = 14 * 3600;

    std::int64_t
    floor_div(std::int64_t a, std::int64_t b) {
      const std::int64_t q = a / b;
      return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
    }

    // -- Instants

    std::partial_ordering
    compare_instants(const instant& a, const instant& b) {
      return std::tie(a.seconds, a.nanoseconds) <=>
             std::tie(b.seconds, b.nanoseconds);
    }

    instant
    shifted(const instant& t, std::int64_t seconds) {
      return instant{t.seconds + seconds, t.nanoseconds};
    }

    std::partial_ordering
    reversed(std::partial_ordering order) {
      if (order == std::partial_ordering::less) {
        return std::partial_ordering::greater;
      } else if (order == std::partial_ordering::greater) {
        return std::partial_ordering::less;
      } else {
        return order;
      }
    }

    // -- Dates and times

    instant
    at_utc(const temporal& t) {
      return shifted(t.local, -std::int64_t{*t.zone_minutes} * 60);
    }

    // One value has a zone and the other has none.  The value without a
    // zone could have any zone from -14:00 to +14:00.
    std::partial_ordering
    compare_zoned_with_local(const temporal& zoned, const temporal& local) {
      const instant p = at_utc(zoned);
      if (compare_instants(p, shifted(local.local, -zone_limit_seconds)) ==
          std::partial_ordering::less) {
        return std::partial_ordering::less;
      } else if (compare_instants(p,
                                  shifted(local.local, zone_limit_seconds)) ==
                 std::partial_ordering::greater) {
        return std::partial_ordering::greater;
      } else {
        return std::partial_ordering::unordered;
      }
    }

    std::partial_ordering
    compare_temporals(const temporal& a, const temporal& b) {
      if (a.zone_minutes && b.zone_minutes) {
        return compare_instants(at_utc(a), at_utc(b));
      } else if (!a.zone_minutes && !b.zone_minutes) {
        return compare_instants(a.local, b.local);
      } else if (a.zone_minutes) {
        return compare_zoned_with_local(a, b);
      } else {
        return reversed(compare_zoned_with_local(b, a));
      }
    }

    // -- Durations

    struct reference_month {
      std::int64_t year;
      unsigned month;
    };

    // The four reference dates of XSD (each at 00:00:00).
    constexpr std::array<reference_month, 4> reference_months = {
        {{1696, 9}, {1697, 2}, {1903, 3}, {1903, 7}}};

    instant
    added_to_reference(const reference_month& ref, const duration_value& d) {
      const std::int64_t total =
          ref.year * 12 + static_cast<std::int64_t>(ref.month) - 1 + d.months;
      const std::int64_t year = floor_div(total, 12);
      const auto month = static_cast<unsigned>(total - year * 12) + 1;
      return instant{days_from_civil(year, month, 1) * seconds_per_day +
                         d.span.seconds,
                     d.span.nanoseconds};
    }

    // The order holds when it is the same at all four reference dates.  Two
    // durations are equal only when both parts are equal: the same instants
    // at the four dates do not make two different durations equal.
    std::partial_ordering
    compare_durations(const duration_value& a, const duration_value& b) {
      std::partial_ordering result =
          compare_instants(added_to_reference(reference_months[0], a),
                           added_to_reference(reference_months[0], b));
      for (std::size_t i = 1; i < reference_months.size(); ++i) {
        const auto next =
            compare_instants(added_to_reference(reference_months[i], a),
                             added_to_reference(reference_months[i], b));
        if (next != result) { return std::partial_ordering::unordered; }
      }
      const bool is_same_duration = a.months == b.months &&
                                    a.span.seconds == b.span.seconds &&
                                    a.span.nanoseconds == b.span.nanoseconds;
      if (result != std::partial_ordering::equivalent || is_same_duration) {
        return result;
      } else {
        return std::partial_ordering::unordered;
      }
    }

    // -- The data of one alternative

    std::partial_ordering
    only_equality(bool equal) {
      return equal ? std::partial_ordering::equivalent
                   : std::partial_ordering::unordered;
    }

    struct data_comparer {
      template <typename T, typename U>
      std::partial_ordering
      operator()(const T&, const U&) const {
        return std::partial_ordering::unordered;
      }

      std::partial_ordering
      operator()(const std::string& a, const std::string& b) const {
        return only_equality(a == b);
      }

      std::partial_ordering
      operator()(bool a, bool b) const {
        return only_equality(a == b);
      }

      std::partial_ordering
      operator()(const xb::decimal& a, const xb::decimal& b) const {
        return a <=> b;
      }

      std::partial_ordering
      operator()(double a, double b) const {
        // In XSD, NaN is the same value as NaN.
        if (std::isnan(a) && std::isnan(b)) {
          return std::partial_ordering::equivalent;
        } else {
          return a <=> b;
        }
      }

      std::partial_ordering
      operator()(const temporal& a, const temporal& b) const {
        return compare_temporals(a, b);
      }

      std::partial_ordering
      operator()(const duration_value& a, const duration_value& b) const {
        return compare_durations(a, b);
      }
    };

    std::partial_ordering
    compare_lists(const std::vector<value>& a, const std::vector<value>& b) {
      if (a.size() != b.size()) { return std::partial_ordering::unordered; }
      for (std::size_t i = 0; i < a.size(); ++i) {
        if (compare(a[i], b[i]) != std::partial_ordering::equivalent) {
          return std::partial_ordering::unordered;
        }
      }
      return std::partial_ordering::equivalent;
    }

  } // namespace

  std::partial_ordering
  compare(const value& a, const value& b) {
    if (a.kind != b.kind) {
      return std::partial_ordering::unordered;
    } else if (a.kind == primitive::list) {
      return compare_lists(a.items, b.items);
    } else {
      return std::visit(data_comparer{}, a.data, b.data);
    }
  }

  bool
  has_order(primitive kind) {
    switch (kind) {
      case primitive::decimal:
      case primitive::float32:
      case primitive::float64:
      case primitive::duration:
      case primitive::date_time:
      case primitive::time:
      case primitive::date:
      case primitive::g_year_month:
      case primitive::g_year:
      case primitive::g_month_day:
      case primitive::g_day:
      case primitive::g_month:
        return true;
      default:
        return false;
    }
  }

  std::int64_t
  days_from_civil(std::int64_t year, unsigned month, unsigned day) {
    // The algorithm of Howard Hinnant, with eras of 400 years.
    year -= month <= 2 ? 1 : 0;
    const std::int64_t era = floor_div(year, 400);
    const auto year_of_era = static_cast<unsigned>(year - era * 400);
    const unsigned day_of_year =
        (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const unsigned day_of_era =
        year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + static_cast<std::int64_t>(day_of_era) - 719468;
  }

  unsigned
  days_in_month(std::int64_t year, unsigned month) {
    static constexpr std::array<unsigned, 12> table = {31, 28, 31, 30, 31, 30,
                                                       31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return (month == 2 && leap) ? 29 : table[month - 1];
  }

} // namespace xb::validation::detail
