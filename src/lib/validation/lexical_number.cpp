// The lexical rules of the number types: decimal, integer, float and double.

#include "lexical_rules.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace xb::validation::detail {

  namespace {

    bool
    is_digit(char c) {
      return c >= '0' && c <= '9';
    }

    std::size_t
    digit_run(std::string_view text, std::size_t from) {
      std::size_t end = from;
      while (end < text.size() && is_digit(text[end])) {
        ++end;
      }
      return end - from;
    }

    std::size_t
    sign_length(std::string_view text) {
      return (!text.empty() && (text[0] == '+' || text[0] == '-')) ? 1 : 0;
    }

    // -- Decimal and integer

    // (\+|-)?([0-9]+(\.[0-9]*)?|\.[0-9]+)
    bool
    has_decimal_shape(std::string_view text) {
      std::size_t at = sign_length(text);
      const std::size_t whole = digit_run(text, at);
      at += whole;
      if (at == text.size()) { return whole > 0; }
      if (text[at] != '.') { return false; }
      ++at;
      const std::size_t fraction = digit_run(text, at);
      return at + fraction == text.size() && (whole > 0 || fraction > 0);
    }

    // (\+|-)?[0-9]+
    bool
    has_integer_shape(std::string_view text) {
      const std::size_t at = sign_length(text);
      return at < text.size() && digit_run(text, at) == text.size() - at;
    }

    parse_outcome
    decimal_value(std::string_view text) {
      try {
        return accepted(value{primitive::decimal, xb::decimal(text), {}});
      } catch (const std::exception&) {
        return rejected("The number has too many digits.");
      }
    }

    parse_outcome
    parse_decimal(std::string_view text) {
      if (has_decimal_shape(text)) {
        return decimal_value(text);
      } else {
        return rejected("The text is not a decimal number.");
      }
    }

    parse_outcome
    parse_integer(std::string_view text) {
      if (has_integer_shape(text)) {
        return decimal_value(text);
      } else {
        return rejected("The text is not an integer.");
      }
    }

    // -- Float and double

    struct float_shape {
      bool valid = false;
      std::string_view mantissa_whole; // the digits before the point
      std::string_view mantissa_fraction;
      std::int64_t exponent = 0; // saturated at +-100000
    };

    std::int64_t
    saturated_exponent(std::string_view digits, bool negative) {
      std::int64_t result = 0;
      for (char c : digits) {
        result = result * 10 + (c - '0');
        if (result > 100000) { result = 100000; }
      }
      return negative ? -result : result;
    }

    // (\+|-)?([0-9]+(\.[0-9]*)?|\.[0-9]+)([Ee](\+|-)?[0-9]+)?
    float_shape
    read_float_shape(std::string_view text) {
      float_shape shape;
      std::size_t at = sign_length(text);
      const std::size_t whole = digit_run(text, at);
      shape.mantissa_whole = text.substr(at, whole);
      at += whole;
      std::size_t fraction = 0;
      if (at < text.size() && text[at] == '.') {
        ++at;
        fraction = digit_run(text, at);
        shape.mantissa_fraction = text.substr(at, fraction);
        at += fraction;
      }
      bool exponent_ok = true;
      if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
        ++at;
        const std::size_t exponent_sign = sign_length(text.substr(at));
        const std::size_t exponent_digits = digit_run(text, at + exponent_sign);
        shape.exponent =
            saturated_exponent(text.substr(at + exponent_sign, exponent_digits),
                               exponent_sign == 1 && text[at] == '-');
        at += exponent_sign + exponent_digits;
        exponent_ok = exponent_digits > 0;
      }
      shape.valid =
          exponent_ok && at == text.size() && (whole > 0 || fraction > 0);
      return shape;
    }

    bool
    only_zeros(std::string_view digits) {
      return digits.find_first_not_of('0') == std::string_view::npos;
    }

    // The power of ten of the first significant digit, plus one.
    std::int64_t
    magnitude_of(const float_shape& shape) {
      const auto lead = shape.mantissa_whole.find_first_not_of('0');
      if (lead != std::string_view::npos) {
        return static_cast<std::int64_t>(shape.mantissa_whole.size() - lead) +
               shape.exponent;
      } else {
        const auto first = shape.mantissa_fraction.find_first_not_of('0');
        return -static_cast<std::int64_t>(first) + shape.exponent;
      }
    }

    template <typename Float>
    double
    read_float(std::string_view text, const float_shape& shape) {
      const std::size_t sign = sign_length(text);
      const bool negative = sign == 1 && text[0] == '-';
      const auto digits = text.substr(sign);
      Float result = 0;
      const auto [end, error] =
          std::from_chars(digits.data(), digits.data() + digits.size(), result);
      (void)end;
      double out;
      if (error == std::errc()) {
        out = static_cast<double>(result);
      } else if (only_zeros(shape.mantissa_whole) &&
                 only_zeros(shape.mantissa_fraction)) {
        out = 0.0;
      } else if (magnitude_of(shape) > 0) {
        out = std::numeric_limits<double>::infinity();
      } else {
        out = 0.0;
      }
      return negative ? -out : out;
    }

    parse_outcome
    float_outcome(rule r, double number) {
      return accepted(value{primitive_of(r), number, {}});
    }

    parse_outcome
    parse_floating(rule r, std::string_view text) {
      const std::size_t sign = sign_length(text);
      const bool negative = sign == 1 && text[0] == '-';
      const auto unsigned_text = text.substr(sign);
      const auto shape = read_float_shape(text);
      if (text == "NaN") {
        return float_outcome(r, std::numeric_limits<double>::quiet_NaN());
      } else if (unsigned_text == "INF") {
        const double infinity = std::numeric_limits<double>::infinity();
        return float_outcome(r, negative ? -infinity : infinity);
      } else if (shape.valid) {
        return float_outcome(r, r == rule::float32
                                    ? read_float<float>(text, shape)
                                    : read_float<double>(text, shape));
      } else {
        return rejected("The text is not a floating-point number.");
      }
    }

  } // namespace

  // -- Public

  parse_outcome
  parse_number_rule(rule r, std::string_view text) {
    switch (r) {
      case rule::decimal:
        return parse_decimal(text);
      case rule::integer:
        return parse_integer(text);
      default:
        return parse_floating(r, text);
    }
  }

  digit_counts
  count_digits(std::string_view decimal_text) {
    std::string_view digits = decimal_text.substr(sign_length(decimal_text));
    const auto point = digits.find('.');
    std::string_view whole = digits.substr(0, point);
    std::string_view fraction = point == std::string_view::npos
                                    ? std::string_view{}
                                    : digits.substr(point + 1);
    const auto first = whole.find_first_not_of('0');
    whole = first == std::string_view::npos ? std::string_view{}
                                            : whole.substr(first);
    const auto last = fraction.find_last_not_of('0');
    fraction = last == std::string_view::npos ? std::string_view{}
                                              : fraction.substr(0, last + 1);
    // XSD: a value needs at least one digit, and the point counts the
    // digits after it also when the integer part is zero.
    const std::size_t total =
        std::max<std::size_t>(1, whole.size() + fraction.size());
    return digit_counts{total, fraction.size()};
  }

} // namespace xb::validation::detail
