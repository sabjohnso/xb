#pragma once

// A reference for the arithmetic of whole numbers on the text of their digits.
//
// The functions use no xb type.  They do the school methods (carry, borrow,
// long multiplication) on the characters, so a test can compare xb::integer
// and xb::decimal with a value that does not come from the code under test.
//
// A signed number is a sign and a magnitude.  A magnitude is a text of
// decimal digits without leading zeros; the zero is "0".  The zero is never
// negative.

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace digit_text {

  struct number {
    bool negative = false;
    std::string digits = "0";
  };

  // The digits without their leading zeros ("0" when no digit is left).
  inline std::string
  strip_leading_zeros(const std::string& digits) {
    const auto first = digits.find_first_not_of('0');
    return first == std::string::npos ? std::string("0") : digits.substr(first);
  }

  inline number
  make_number(bool negative, const std::string& digits) {
    const auto stripped = strip_leading_zeros(digits);
    return {negative && stripped != "0", stripped};
  }

  // A text with an optional sign ('-' or '+') and the digits.
  inline number
  parse_number(const std::string& text) {
    const bool has_sign = !text.empty() && (text[0] == '-' || text[0] == '+');
    return make_number(has_sign && text[0] == '-',
                       text.substr(has_sign ? 1 : 0));
  }

  inline std::string
  format_number(const number& n) {
    return (n.negative ? "-" : "") + n.digits;
  }

  // -1, 0 or 1.  Both magnitudes are without leading zeros.
  inline int
  compare_magnitude(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) {
      return a.size() < b.size() ? -1 : 1;
    } else {
      const int order = a.compare(b);
      return order < 0 ? -1 : (order > 0 ? 1 : 0);
    }
  }

  inline std::string
  add_magnitude(const std::string& a, const std::string& b) {
    std::string out;
    int carry = 0;
    for (std::size_t i = 0; i < std::max(a.size(), b.size()) || carry != 0;
         ++i) {
      const int da = i < a.size() ? a[a.size() - 1 - i] - '0' : 0;
      const int db = i < b.size() ? b[b.size() - 1 - i] - '0' : 0;
      const int sum = da + db + carry;
      out.push_back(static_cast<char>('0' + sum % 10));
      carry = sum / 10;
    }
    std::reverse(out.begin(), out.end());
    return strip_leading_zeros(out);
  }

  // The magnitude a must not be smaller than b.
  inline std::string
  subtract_magnitude(const std::string& a, const std::string& b) {
    std::string out;
    int borrow = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      const int da = a[a.size() - 1 - i] - '0';
      const int db = i < b.size() ? b[b.size() - 1 - i] - '0' : 0;
      int diff = da - db - borrow;
      borrow = diff < 0 ? 1 : 0;
      if (diff < 0) { diff += 10; }
      out.push_back(static_cast<char>('0' + diff));
    }
    std::reverse(out.begin(), out.end());
    return strip_leading_zeros(out);
  }

  inline std::string
  multiply_magnitude(const std::string& a, const std::string& b) {
    std::vector<int> cells(a.size() + b.size(), 0);
    for (std::size_t i = 0; i < a.size(); ++i) {
      for (std::size_t j = 0; j < b.size(); ++j) {
        cells[i + j + 1] += (a[i] - '0') * (b[j] - '0');
      }
    }
    for (std::size_t k = cells.size(); k-- > 1;) {
      cells[k - 1] += cells[k] / 10;
      cells[k] %= 10;
    }
    std::string out;
    for (const int cell : cells) {
      out.push_back(static_cast<char>('0' + cell));
    }
    return strip_leading_zeros(out);
  }

  inline number
  negate(const number& n) {
    return make_number(!n.negative, n.digits);
  }

  inline number
  add(const number& a, const number& b) {
    if (a.negative == b.negative) {
      return make_number(a.negative, add_magnitude(a.digits, b.digits));
    } else {
      const int order = compare_magnitude(a.digits, b.digits);
      if (order == 0) {
        return number{};
      } else if (order > 0) {
        return make_number(a.negative, subtract_magnitude(a.digits, b.digits));
      } else {
        return make_number(b.negative, subtract_magnitude(b.digits, a.digits));
      }
    }
  }

  inline number
  subtract(const number& a, const number& b) {
    return add(a, negate(b));
  }

  inline number
  multiply(const number& a, const number& b) {
    return make_number(a.negative != b.negative,
                       multiply_magnitude(a.digits, b.digits));
  }

  // An upper bound for the number of limbs of 32 bits that a number of the
  // given count of decimal digits needs.  (A digit needs less than 3.322
  // bits.)
  inline std::size_t
  limbs_for_digits(std::size_t digits) {
    return digits * 3322 / 1000 / 32 + 2;
  }

  // -1, 0 or 1.
  inline int
  compare(const number& a, const number& b) {
    if (a.negative != b.negative) {
      return a.negative ? -1 : 1;
    } else {
      const int order = compare_magnitude(a.digits, b.digits);
      return a.negative ? -order : order;
    }
  }

} // namespace digit_text
