#pragma once
#include <algorithm>
#include <charconv>
#include <concepts>
#include <limits>
#include <string_view>

namespace xb {
  struct decimal_digit_counts {
    std::size_t total;
    std::size_t fraction;
  };

  // The input is a valid decimal lexical value with whitespace removed.
  inline decimal_digit_counts
  decimal_digits(std::string_view decimal_text) {
    std::string_view digits = decimal_text.substr(
        decimal_text.starts_with('+') || decimal_text.starts_with('-') ? 1 : 0);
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
    return decimal_digit_counts{total, fraction.size()};
  }

  template <std::integral T>
  decimal_digit_counts
  decimal_digits(T value) {
    char text[std::numeric_limits<T>::digits10 + 3];
    const auto result = std::to_chars(text, text + sizeof(text), value);
    return decimal_digits(
        std::string_view(text, static_cast<std::size_t>(result.ptr - text)));
  }
} // namespace xb
