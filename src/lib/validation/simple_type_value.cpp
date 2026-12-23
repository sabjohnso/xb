#include "simple_type_value.hpp"

#include <array>
#include <cmath>

namespace xb::validation::detail {

  namespace {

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

  unsigned
  days_in_month(std::int64_t year, unsigned month) {
    static constexpr std::array<unsigned, 12> table = {31, 28, 31, 30, 31, 30,
                                                       31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return (month == 2 && leap) ? 29 : table[month - 1];
  }

} // namespace xb::validation::detail
