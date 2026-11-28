// The lexical rules of the date, time and duration types.
//
// The existing xb::date, xb::date_time, xb::time and xb::duration parsers
// do not check the digits of a zone, the fraction of a second or the order of
// the designators of a duration, so they are not strict enough to decide
// validity.  These rules scan the text with a small format and compute the
// order key that compare() needs.

#include "lexical_rules.hpp"

#include <array>
#include <cstdint>

namespace xb::validation::detail {

  namespace {

    constexpr std::int64_t seconds_per_day = 86400;
    constexpr std::size_t most_digits = 9; // of a year and of each number

    // -- A cursor over the text

    class cursor {
      std::string_view text_;
      std::size_t at_ = 0;

    public:
      explicit cursor(std::string_view text) : text_(text) {}

      bool
      at_end() const {
        return at_ >= text_.size();
      }

      bool
      next_is(char c) const {
        return !at_end() && text_[at_] == c;
      }

      bool
      next_is_digit() const {
        return !at_end() && text_[at_] >= '0' && text_[at_] <= '9';
      }

      char
      peek() const {
        return at_end() ? '\0' : text_[at_];
      }

      bool
      take(char c) {
        const bool matches = next_is(c);
        if (matches) { ++at_; }
        return matches;
      }

      // The digits at the cursor, as text.  The cursor moves past them.
      std::string_view
      take_digits() {
        const std::size_t start = at_;
        while (next_is_digit()) {
          ++at_;
        }
        return text_.substr(start, at_ - start);
      }

      // Exactly count digits, as a number, or nullopt.
      std::optional<unsigned>
      take_fixed(std::size_t count) {
        const auto digits = take_digits();
        if (digits.size() != count) { return std::nullopt; }
        unsigned number = 0;
        for (char c : digits) {
          number = number * 10 + static_cast<unsigned>(c - '0');
        }
        return number;
      }
    };

    std::int64_t
    to_number(std::string_view digits) {
      std::int64_t number = 0;
      for (char c : digits) {
        number = number * 10 + (c - '0');
      }
      return number;
    }

    // The digits without the zeros at the start.
    std::string_view
    without_leading_zeros(std::string_view digits) {
      const auto first = digits.find_first_not_of('0');
      return first == std::string_view::npos ? std::string_view()
                                             : digits.substr(first);
    }

    // The digits after a decimal point as nanoseconds.  Returns nullopt when
    // a digit after the ninth is not zero.
    std::optional<std::int32_t>
    nanoseconds_of(std::string_view digits) {
      std::int32_t nanoseconds = 0;
      for (std::size_t i = 0; i < most_digits; ++i) {
        nanoseconds =
            nanoseconds * 10 + (i < digits.size() ? digits[i] - '0' : 0);
      }
      const bool rest_is_zero =
          digits.size() <= most_digits ||
          digits.substr(most_digits).find_first_not_of('0') ==
              std::string_view::npos;
      return rest_is_zero ? std::optional<std::int32_t>(nanoseconds)
                          : std::nullopt;
    }

    // -- Dates and times: the fields of a text

    struct fields {
      std::int64_t year = 1972;
      unsigned month = 1;
      unsigned day = 1;
      unsigned hour = 0;
      unsigned minute = 0;
      unsigned second = 0;
      std::int32_t nanoseconds = 0;
      std::optional<std::int32_t> zone_minutes;
    };

    // A format is a string of directives:
    //   Y a year        M a month        D a day of the month
    //   h an hour       m a minute       s a second, with its fraction
    //   z an optional zone               Z a zone that must be there
    // Each other character stands for itself.
    class format_scanner {
      cursor cur_;
      fields found_;

      bool
      scan_year() {
        const bool negative = cur_.take('-');
        const auto digits = cur_.take_digits();
        const bool shape_ok = digits.size() >= 4 &&
                              digits.size() <= most_digits &&
                              (digits.size() == 4 || digits[0] != '0');
        if (shape_ok) {
          found_.year = negative ? -to_number(digits) : to_number(digits);
        }
        return shape_ok;
      }

      bool
      scan_in_range(unsigned& target, unsigned low, unsigned high) {
        const auto number = cur_.take_fixed(2);
        const bool in_range = number && *number >= low && *number <= high;
        if (in_range) { target = *number; }
        return in_range;
      }

      bool
      scan_second() {
        const bool whole_ok = scan_in_range(found_.second, 0, 59);
        if (whole_ok && cur_.take('.')) {
          const auto digits = cur_.take_digits();
          const auto nanoseconds = nanoseconds_of(digits);
          const bool fraction_ok = !digits.empty() && nanoseconds.has_value();
          if (fraction_ok) { found_.nanoseconds = *nanoseconds; }
          return fraction_ok;
        } else {
          return whole_ok;
        }
      }

      // Z | [+-]hh:mm with hh 00 to 13 and mm 00 to 59, or 14:00.
      bool
      scan_zone() {
        if (cur_.take('Z')) {
          found_.zone_minutes = 0;
          return true;
        } else if (cur_.next_is('+') || cur_.next_is('-')) {
          const bool negative = cur_.take('-');
          if (!negative) { cur_.take('+'); }
          const auto hours = cur_.take_fixed(2);
          const bool colon = cur_.take(':');
          const auto minutes = cur_.take_fixed(2);
          const bool in_range =
              hours && minutes && colon && *minutes <= 59 &&
              (*hours < 14 || (*hours == 14 && *minutes == 0));
          if (in_range) {
            const auto total =
                static_cast<std::int32_t>(*hours * 60 + *minutes);
            found_.zone_minutes = negative ? -total : total;
          }
          return in_range;
        } else {
          return false;
        }
      }

      bool
      scan_directive(char directive) {
        switch (directive) {
          case 'Y':
            return scan_year();
          case 'M':
            return scan_in_range(found_.month, 1, 12);
          case 'D':
            return scan_in_range(found_.day, 1, 31);
          case 'h':
            return scan_in_range(found_.hour, 0, 24);
          case 'm':
            return scan_in_range(found_.minute, 0, 59);
          case 's':
            return scan_second();
          case 'z':
            return cur_.at_end() || scan_zone();
          case 'Z':
            return scan_zone();
          default:
            return cur_.take(directive);
        }
      }

    public:
      format_scanner(std::string_view text, fields defaults)
          : cur_(text), found_(defaults) {}

      // The fields, or nullopt when the text does not have the format.
      std::optional<fields>
      scan(std::string_view format) {
        for (char directive : format) {
          if (!scan_directive(directive)) { return std::nullopt; }
        }
        return cur_.at_end() ? std::optional<fields>(found_) : std::nullopt;
      }
    };

    // -- Dates and times: the meaning of the fields

    bool
    fields_are_consistent(const fields& f) {
      const bool day_ok = f.day <= days_in_month(f.year, f.month);
      const bool end_of_day_ok =
          f.hour < 24 || (f.minute == 0 && f.second == 0 && f.nanoseconds == 0);
      return day_ok && end_of_day_ok;
    }

    // The local time.  The hour 24 is the start of the next day.  A time of
    // day has no date, so its hour 24 is the hour 0.
    instant
    local_instant(const fields& f, bool is_time_of_day) {
      const unsigned hour = is_time_of_day ? f.hour % 24 : f.hour;
      const std::int64_t day = days_from_civil(f.year, f.month, f.day);
      return instant{day * seconds_per_day + hour * 3600 + f.minute * 60 +
                         f.second,
                     f.nanoseconds};
    }

    struct temporal_format {
      std::string_view directives;
      fields defaults;
    };

    // The reference values of XSD for the missing parts: the year 1972 (a
    // leap year), and December for a day without a month.
    temporal_format
    format_of(rule r) {
      fields december;
      december.month = 12;
      switch (r) {
        case rule::date_time:
          return {"Y-M-DTh:m:sz", {}};
        case rule::date_time_stamp:
          return {"Y-M-DTh:m:sZ", {}};
        case rule::time:
          return {"h:m:sz", {}};
        case rule::date:
          return {"Y-M-Dz", {}};
        case rule::g_year_month:
          return {"Y-Mz", {}};
        case rule::g_year:
          return {"Yz", {}};
        case rule::g_month_day:
          return {"--M-Dz", {}};
        case rule::g_day:
          return {"---Dz", december};
        default:
          return {"--Mz", {}};
      }
    }

    parse_outcome
    parse_date_or_time(rule r, std::string_view text) {
      const auto format = format_of(r);
      const auto found =
          format_scanner(text, format.defaults).scan(format.directives);
      if (found && fields_are_consistent(*found)) {
        return accepted(value{primitive_of(r),
                              temporal{local_instant(*found, r == rule::time),
                                       found->zone_minutes},
                              {}});
      } else {
        return rejected("The text is not a valid date or time of this type.");
      }
    }

    // -- Durations

    struct number {
      std::int64_t whole = 0;
      std::int32_t nanoseconds = 0;
      bool has_fraction = false;
    };

    // The numbers of one part of a duration, one for each designator.
    using part = std::array<std::optional<number>, 3>;

    struct part_result {
      bool valid = false;
      part numbers;
    };

    class duration_scanner {
      cursor cur_;

      // A number, and its fraction when allowed.  The fraction of a number
      // needs a designator that allows it.
      std::optional<number>
      scan_number(bool allow_fraction) {
        const auto digits = cur_.take_digits();
        const auto significant = without_leading_zeros(digits);
        number result;
        // The leading zeros do not count: P0000000001Y is one year.
        bool valid = !digits.empty() && significant.size() <= most_digits;
        if (valid) { result.whole = to_number(significant); }
        if (valid && allow_fraction && cur_.take('.')) {
          const auto fraction = cur_.take_digits();
          const auto nanoseconds = nanoseconds_of(fraction);
          valid = !fraction.empty() && nanoseconds.has_value();
          if (valid) {
            result.nanoseconds = *nanoseconds;
            result.has_fraction = true;
          }
        }
        return valid ? std::optional<number>(result) : std::nullopt;
      }

      // Numbers with designators, in the order of the designators.
      part_result
      scan_part(std::string_view designators, bool seconds_have_fraction) {
        part_result result;
        std::size_t used = 0; // the designators before this index are past
        result.valid = true;
        while (result.valid && cur_.next_is_digit()) {
          const auto n = scan_number(seconds_have_fraction);
          const auto at = designators.find(cur_.peek());
          const bool designator_ok =
              n && at != std::string_view::npos && at >= used;
          const bool fraction_ok = !n || !n->has_fraction || at == 2;
          result.valid = designator_ok && fraction_ok;
          if (result.valid) {
            cur_.take(designators[at]);
            result.numbers[at] = n;
            used = at + 1;
          }
        }
        return result;
      }

    public:
      explicit duration_scanner(std::string_view text) : cur_(text) {}

      struct scanned {
        bool valid = false;
        bool negative = false;
        part date;
        part time;
        bool has_time_marker = false;
      };

      scanned
      scan() {
        scanned out;
        out.negative = cur_.take('-');
        if (cur_.take('P')) {
          const auto date = scan_part("YMD", false);
          out.date = date.numbers;
          out.has_time_marker = date.valid && cur_.take('T');
          const auto time = out.has_time_marker ? scan_part("HMS", true)
                                                : part_result{true, {}};
          out.time = time.numbers;
          out.valid = date.valid && time.valid && cur_.at_end();
        }
        return out;
      }
    };

    bool
    has_any(const part& p) {
      return p[0] || p[1] || p[2];
    }

    std::int64_t
    whole_of(const std::optional<number>& n) {
      return n ? n->whole : 0;
    }

    // The scan has the parts that the type allows.
    bool
    parts_fit(rule r, const duration_scanner::scanned& s) {
      const bool some = has_any(s.date) || has_any(s.time);
      const bool time_ok = !s.has_time_marker || has_any(s.time);
      switch (r) {
        case rule::day_time_duration:
          return some && time_ok && !s.date[0] && !s.date[1];
        case rule::year_month_duration:
          return some && !s.date[2] && !s.has_time_marker;
        default:
          return some && time_ok;
      }
    }

    duration_value
    duration_of(const duration_scanner::scanned& s) {
      const std::int64_t months =
          whole_of(s.date[0]) * 12 + whole_of(s.date[1]);
      const std::int64_t seconds =
          whole_of(s.date[2]) * seconds_per_day + whole_of(s.time[0]) * 3600 +
          whole_of(s.time[1]) * 60 + whole_of(s.time[2]);
      const std::int32_t nanoseconds = s.time[2] ? s.time[2]->nanoseconds : 0;
      if (!s.negative) {
        return duration_value{months, {seconds, nanoseconds}};
      } else if (nanoseconds == 0) {
        return duration_value{-months, {-seconds, 0}};
      } else {
        return duration_value{-months,
                              {-seconds - 1, 1000000000 - nanoseconds}};
      }
    }

    parse_outcome
    parse_duration(rule r, std::string_view text) {
      const auto scanned = duration_scanner(text).scan();
      if (scanned.valid && parts_fit(r, scanned)) {
        return accepted(value{primitive::duration, duration_of(scanned), {}});
      } else {
        return rejected("The text is not a valid duration of this type.");
      }
    }

  } // namespace

  // -- Public

  parse_outcome
  parse_temporal_rule(rule r, std::string_view text) {
    switch (r) {
      case rule::duration:
      case rule::day_time_duration:
      case rule::year_month_duration:
        return parse_duration(r, text);
      default:
        return parse_date_or_time(r, text);
    }
  }

} // namespace xb::validation::detail
