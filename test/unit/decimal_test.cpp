#include <xb/decimal.hpp>

#include <xb/integer.hpp>

#include "digit_text.hpp"
#include "growth_ratio.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

TEST_CASE("decimal rejects digit strings beyond the configured cap",
          "[decimal][security][DoS]") {
  // Total digit count (across the integer and fractional parts) is
  // bounded so a hostile element body cannot allocate megabytes inside
  // the parser.
  std::string huge = "0." + std::string(8000, '1');
  REQUIRE_THROWS_AS(xb::decimal{huge}, std::length_error);
}

TEST_CASE("decimal accepts a value at exactly the digit cap",
          "[decimal][security]") {
  std::string at_cap = std::string(2048, '1') + "." + std::string(2048, '1');
  REQUIRE_NOTHROW(xb::decimal{at_cap});
}

TEST_CASE("decimal default construction is zero", "[decimal]") {
  xb::decimal d;
  CHECK(d.is_zero());
  CHECK(d.to_string() == "0.0");
}

TEST_CASE("decimal construction from string", "[decimal]") {
  SECTION("zero forms all normalize") {
    CHECK(xb::decimal("0").to_string() == "0.0");
    CHECK(xb::decimal("0.0").to_string() == "0.0");
    CHECK(xb::decimal("-0.0").to_string() == "0.0");
    CHECK(xb::decimal("0.00").to_string() == "0.0");
  }
  SECTION("integer input gets .0 suffix") {
    CHECK(xb::decimal("100").to_string() == "100.0");
    CHECK(xb::decimal("-42").to_string() == "-42.0");
  }
  SECTION("trailing zeros absorbed") {
    CHECK(xb::decimal("1.50").to_string() == "1.5");
    CHECK(xb::decimal("1.00").to_string() == "1.0");
    CHECK(xb::decimal("10.0").to_string() == "10.0");
  }
  SECTION("small fractional") {
    CHECK(xb::decimal("0.1").to_string() == "0.1");
    CHECK(xb::decimal("0.01").to_string() == "0.01");
    CHECK(xb::decimal("0.001").to_string() == "0.001");
  }
  SECTION("negative fractional") {
    CHECK(xb::decimal("-3.14").to_string() == "-3.14");
  }
  SECTION("large value") {
    CHECK(xb::decimal("123456789.987654321").to_string() ==
          "123456789.987654321");
  }
  SECTION("plus sign allowed") {
    CHECK(xb::decimal("+1.5").to_string() == "1.5");
  }
}

TEST_CASE("decimal construction from invalid string throws", "[decimal]") {
  CHECK_THROWS_AS(xb::decimal(""), std::invalid_argument);
  CHECK_THROWS_AS(xb::decimal("abc"), std::invalid_argument);
  CHECK_THROWS_AS(xb::decimal("1.2.3"), std::invalid_argument);
  CHECK_THROWS_AS(xb::decimal("."), std::invalid_argument);
  CHECK_THROWS_AS(xb::decimal("-."), std::invalid_argument);
}

TEST_CASE("decimal equality and comparison", "[decimal]") {
  SECTION("equal values") {
    CHECK(xb::decimal("1.5") == xb::decimal("1.5"));
    CHECK(xb::decimal("1.50") == xb::decimal("1.5"));
    CHECK(xb::decimal("0") == xb::decimal("0.0"));
    CHECK(xb::decimal("-0") == xb::decimal("0"));
  }
  SECTION("ordering") {
    CHECK(xb::decimal("1.0") < xb::decimal("2.0"));
    CHECK(xb::decimal("-1.0") < xb::decimal("1.0"));
    CHECK(xb::decimal("1.1") < xb::decimal("1.2"));
    CHECK(xb::decimal("1.9") < xb::decimal("10.0"));
    CHECK(xb::decimal("-2.0") < xb::decimal("-1.0"));
  }
  SECTION("spaceship returns strong_ordering") {
    auto cmp = xb::decimal("1.0") <=> xb::decimal("2.0");
    CHECK(cmp == std::strong_ordering::less);
  }
}

TEST_CASE("decimal copy and move", "[decimal]") {
  xb::decimal original("3.14159");
  xb::decimal copied = original;
  CHECK(copied == original);
  CHECK(copied.to_string() == "3.14159");

  xb::decimal moved = std::move(original);
  CHECK(moved.to_string() == "3.14159");
}

TEST_CASE("decimal unary negation", "[decimal]") {
  CHECK((-xb::decimal("3.14")).to_string() == "-3.14");
  CHECK((-xb::decimal("-3.14")).to_string() == "3.14");
  CHECK((-xb::decimal("0")).is_zero());
}

TEST_CASE("decimal addition and subtraction", "[decimal]") {
  SECTION("exact: 0.1 + 0.2 = 0.3") {
    CHECK((xb::decimal("0.1") + xb::decimal("0.2")).to_string() == "0.3");
  }
  SECTION("integer-like") {
    CHECK((xb::decimal("1.0") + xb::decimal("2.0")).to_string() == "3.0");
  }
  SECTION("different exponents") {
    CHECK((xb::decimal("1.5") + xb::decimal("0.25")).to_string() == "1.75");
  }
  SECTION("subtraction") {
    CHECK((xb::decimal("1.0") - xb::decimal("0.3")).to_string() == "0.7");
  }
  SECTION("subtraction to zero") {
    CHECK((xb::decimal("1.5") - xb::decimal("1.5")).is_zero());
  }
  SECTION("negative result") {
    CHECK((xb::decimal("1.0") - xb::decimal("3.0")).to_string() == "-2.0");
  }
}

TEST_CASE("decimal multiplication", "[decimal]") {
  SECTION("simple") {
    CHECK((xb::decimal("2.0") * xb::decimal("3.0")).to_string() == "6.0");
  }
  SECTION("fractional") {
    CHECK((xb::decimal("1.5") * xb::decimal("2.5")).to_string() == "3.75");
  }
  SECTION("zero factor") {
    CHECK((xb::decimal("42.0") * xb::decimal("0")).is_zero());
  }
  SECTION("negative") {
    CHECK((xb::decimal("2.0") * xb::decimal("-3.0")).to_string() == "-6.0");
  }
}

TEST_CASE("decimal division", "[decimal]") {
  SECTION("exact") {
    CHECK((xb::decimal("6.0") / xb::decimal("2.0")).to_string() == "3.0");
  }
  SECTION("non-terminating truncated to 28 digits") {
    xb::decimal result = xb::decimal("1.0") / xb::decimal("3.0");
    std::string s = result.to_string();
    // Should start with "0.333..." and have 28 significant digits
    CHECK(s.substr(0, 5) == "0.333");
    // Count digits after decimal point
    auto dot = s.find('.');
    CHECK(dot != std::string::npos);
    // 28 significant digits of 0.333... = 28 digits after decimal point
    CHECK(s.size() - dot - 1 == 28);
  }
  SECTION("division by zero throws") {
    CHECK_THROWS_AS(xb::decimal("1.0") / xb::decimal("0"), std::domain_error);
  }
}

TEST_CASE("decimal construction from double", "[decimal]") {
  SECTION("zero") { CHECK(xb::decimal(0.0).is_zero()); }
  SECTION("simple") { CHECK(xb::decimal(1.5).to_string() == "1.5"); }
  SECTION("negative") { CHECK(xb::decimal(-2.25).to_string() == "-2.25"); }
  SECTION("large value does not crash") {
    xb::decimal d(1e20);
    double round = static_cast<double>(d);
    CHECK(std::abs(round - 1e20) / 1e20 < 1e-10);
  }
  SECTION("small value does not crash") {
    xb::decimal d(1e-10);
    double round = static_cast<double>(d);
    CHECK(std::abs(round - 1e-10) / 1e-10 < 1e-5);
  }
  SECTION("negative zero is zero") { CHECK(xb::decimal(-0.0).is_zero()); }
}

TEST_CASE("decimal explicit conversion to double", "[decimal]") {
  SECTION("zero") { CHECK(static_cast<double>(xb::decimal()) == 0.0); }
  SECTION("simple") { CHECK(static_cast<double>(xb::decimal("1.5")) == 1.5); }
  SECTION("approximate for non-representable") {
    double d = static_cast<double>(xb::decimal("0.1"));
    CHECK(std::abs(d - 0.1) < 1e-15);
  }
}

TEST_CASE("decimal stream output", "[decimal]") {
  std::ostringstream os;
  os << xb::decimal("-3.14");
  CHECK(os.str() == "-3.14");
}

TEST_CASE("decimal hash", "[decimal]") {
  SECTION("equal values hash equal") {
    std::hash<xb::decimal> hasher;
    CHECK(hasher(xb::decimal("1.5")) == hasher(xb::decimal("1.50")));
  }
  SECTION("usable as unordered_map key") {
    std::unordered_map<xb::decimal, int> map;
    map[xb::decimal("3.14")] = 42;
    CHECK(map.at(xb::decimal("3.14")) == 42);
  }
}

TEST_CASE("decimal compound assignment", "[decimal]") {
  xb::decimal a("10.0");
  a += xb::decimal("2.5");
  CHECK(a == xb::decimal("12.5"));

  a -= xb::decimal("3.0");
  CHECK(a == xb::decimal("9.5"));

  a *= xb::decimal("2.0");
  CHECK(a == xb::decimal("19.0"));

  a /= xb::decimal("4.0");
  CHECK(a == xb::decimal("4.75"));
}

// -- The cost of trailing zeros, and the digit cap ---------------------------
//
// Laws:
//   - The text of a decimal gives the value without its leading zeros and
//     without the trailing zeros of its fraction.  The reference below does
//     this on the text of the digits, and the parser gives the same
//     normal form.
//   - The product of two decimals has the normal form of the product of the
//     significands with the sum of the scales.  The sum has the normal form
//     of the sum of the digit texts, aligned to the same scale.  The
//     reference does the school arithmetic on the text of the digits
//     (digit_text.hpp); it does not use xb::integer.
//   - (a + b) - b == a.  Addition and multiplication commute and are
//     associative, and multiplication distributes over addition.
//   - Equal values are equal in all views: texts with the same normal form
//     give decimals that are ==, have the same hash, the same to_string and
//     the order "equivalent".  Texts with different normal forms give
//     decimals that are not equal.
//   - Order: <=> equals the comparison of the signed digit texts aligned to
//     the same scale.  It is a total order: exactly one of <, == and >
//     holds, a < b iff b > a, and it is transitive.  -a reverses it.
//   - Negation: -(-a) == a, a + (-a) == 0, a - b == a + (-b), the text of -a
//     is the text of a with the other sign (and "0.0" stays "0.0"), and
//     -(a * b) == (-a) * b.
//   - Division, for b != 0: (a * b) / b == a, a / 1 == a, a / a == 1,
//     0 / b == 0, (-a) / b == a / (-b) == -(a / b), and the quotient q
//     truncates toward zero: the remainder r = a - q * b is zero or has the
//     sign of a, and |r| < |b| * 10^(ea - eb - 28), where ea and eb are the
//     exponents of the normal forms of a and b.  A division by zero throws.
//   - The work to parse a decimal, or to normalize a result, is not cubic in
//     the number of digits, and trailing zeros cost almost nothing.  The
//     tests compare the growth of the time between two input sizes
//     (growth_ratio.hpp), because the library has no work counter.
//   - Only the digits that set the size of the value count against the cap:
//     the whole part without its leading zeros, and the fraction without its
//     trailing zeros.  The zeros after the point and before the first digit
//     count, because they set the exponent.

namespace {

  // -- The reference: the normal form of a decimal as text

  std::string
  strip_leading_zeros(std::string digits) {
    const auto first = digits.find_first_not_of('0');
    return first == std::string::npos ? std::string() : digits.substr(first);
  }

  std::string
  strip_trailing_zeros(std::string digits) {
    const auto last = digits.find_last_not_of('0');
    return last == std::string::npos ? std::string()
                                     : digits.substr(0, last + 1);
  }

  // The text that decimal::to_string gives for a value.
  std::string
  reference_format(bool negative, std::string whole, std::string fraction) {
    whole = strip_leading_zeros(whole);
    fraction = strip_trailing_zeros(fraction);
    if (whole.empty() && fraction.empty()) {
      return "0.0";
    } else {
      return std::string(negative ? "-" : "") + (whole.empty() ? "0" : whole) +
             "." + (fraction.empty() ? "0" : fraction);
    }
  }

  std::string
  reference_normal_form(const std::string& text) {
    const bool negative = !text.empty() && text[0] == '-';
    const auto start = (negative || text[0] == '+') ? 1u : 0u;
    const auto point = text.find('.');
    const auto whole = text.substr(start, point - start);
    const auto fraction =
        point == std::string::npos ? std::string() : text.substr(point + 1);
    return reference_format(negative, whole, fraction);
  }

  // The significand text and the scale (digits after the point) of a text.
  struct scaled {
    std::string significand;
    std::size_t scale;
  };

  scaled
  scaled_of(const std::string& text) {
    const auto point = text.find('.');
    if (point == std::string::npos) {
      return {text, 0};
    } else {
      return {text.substr(0, point) + text.substr(point + 1),
              text.size() - point - 1};
    }
  }

  // The normal form of the integer text digits, divided by 10^scale.
  std::string
  reference_from_scaled(const std::string& integer_text, std::size_t scale) {
    const bool negative = integer_text[0] == '-';
    std::string digits = negative ? integer_text.substr(1) : integer_text;
    if (digits.size() <= scale) {
      digits.insert(0, scale - digits.size() + 1, '0');
    }
    return reference_format(negative, digits.substr(0, digits.size() - scale),
                            digits.substr(digits.size() - scale));
  }

  std::string
  reference_product(const std::string& a, const std::string& b) {
    const auto sa = scaled_of(a);
    const auto sb = scaled_of(b);
    const auto product =
        digit_text::multiply(digit_text::parse_number(sa.significand),
                             digit_text::parse_number(sb.significand));
    return reference_from_scaled(digit_text::format_number(product),
                                 sa.scale + sb.scale);
  }

  // -- The generators

  rc::Gen<std::string>
  gen_digits(int most) {
    return rc::gen::mapcat(rc::gen::inRange(0, most + 1), [](int count) {
      return rc::gen::container<std::string>(
          static_cast<std::size_t>(count),
          rc::gen::elementOf(std::string("0000123456789")));
    });
  }

  // A decimal text with a sign, leading zeros and trailing zeros.
  rc::Gen<std::string>
  gen_decimal_text_of_size(int most_digits, int most_zeros) {
    return rc::gen::exec([most_digits, most_zeros]() -> std::string {
      const std::string sign =
          *rc::gen::elementOf(std::vector<std::string>{"", "", "-", "+"});
      const std::string leading(
          static_cast<std::size_t>(*rc::gen::inRange(0, 4)), '0');
      const std::string trailing(
          static_cast<std::size_t>(*rc::gen::inRange(0, most_zeros + 1)), '0');
      std::string whole = leading + *gen_digits(most_digits);
      const bool has_point = *rc::gen::arbitrary<bool>();
      if (has_point) {
        const std::string fraction = *gen_digits(most_digits) + trailing;
        if (whole.empty() && fraction.empty()) { whole = "0"; }
        return sign + whole + "." + fraction;
      } else {
        const std::string integral = whole + trailing;
        return sign + (integral.empty() ? "0" : integral);
      }
    });
  }

  // Short texts, and long texts that have more than one limb of digits and
  // many zeros.
  rc::Gen<std::string>
  gen_decimal_text() {
    return rc::gen::oneOf(gen_decimal_text_of_size(12, 29),
                          gen_decimal_text_of_size(300, 500));
  }

  // The text of the digits of a number with the point moved: the signed
  // significand and the scale padded to a common scale.
  std::string
  padded_significand(const std::string& text, std::size_t scale) {
    const auto parts = scaled_of(text.starts_with('+') ? text.substr(1) : text);
    return parts.significand + std::string(scale - parts.scale, '0');
  }

  std::string
  reference_sum(const std::string& a, const std::string& b) {
    const std::size_t scale = std::max(scaled_of(a).scale, scaled_of(b).scale);
    const auto sum =
        digit_text::add(digit_text::parse_number(padded_significand(a, scale)),
                        digit_text::parse_number(padded_significand(b, scale)));
    return reference_from_scaled(digit_text::format_number(sum), scale);
  }

  // -1, 0 or 1: the order of the two values, from the digit texts aligned to
  // the same scale.
  int
  reference_order(const std::string& a, const std::string& b) {
    const std::size_t scale =
        std::max(scaled_of(a.starts_with('+') ? a.substr(1) : a).scale,
                 scaled_of(b.starts_with('+') ? b.substr(1) : b).scale);
    return digit_text::compare(
        digit_text::parse_number(padded_significand(a, scale)),
        digit_text::parse_number(padded_significand(b, scale)));
  }

  int
  order_of(const std::strong_ordering order) {
    return order < 0 ? -1 : (order > 0 ? 1 : 0);
  }

  // The exponent of the normal form: the number of zeros at the end of the
  // whole part (when the fraction is "0"), or minus the digits of the
  // fraction.  The value zero has the exponent 0.
  int
  reference_exponent(const std::string& text) {
    const std::string normal = reference_normal_form(text);
    const auto point = normal.find('.');
    const std::string whole = normal.substr(0, point);
    const std::string fraction = normal.substr(point + 1);
    if (normal == "0.0") {
      return 0;
    } else if (fraction == "0") {
      return static_cast<int>(whole.size() - 1 - whole.find_last_not_of('0'));
    } else {
      return -static_cast<int>(fraction.size());
    }
  }

  // The text of the decimal 10^exponent.
  std::string
  power_of_ten_text(int exponent) {
    return exponent >= 0
               ? "1" + std::string(static_cast<std::size_t>(exponent), '0')
               : "0." +
                     std::string(static_cast<std::size_t>(-exponent - 1), '0') +
                     "1";
  }

  // The text with the other sign.  The zero has no sign.
  std::string
  reference_negation(const std::string& text) {
    const std::string normal = reference_normal_form(text);
    if (normal == "0.0") {
      return normal;
    } else if (normal[0] == '-') {
      return normal.substr(1);
    } else {
      return "-" + normal;
    }
  }

  // The text of n significant digits: the whole part without its leading
  // zeros and the fraction without its trailing zeros.  The first digit of the
  // whole part and the last digit of the fraction are not zero; the digits
  // between them can be zero.  The text has a random sign and random zero
  // padding on both sides of the point.
  rc::Gen<std::string>
  gen_text_with_digit_count(std::size_t count) {
    return rc::gen::exec([count]() -> std::string {
      const std::size_t whole_digits =
          *rc::gen::resize(100, rc::gen::inRange<std::size_t>(0, count + 1));
      const std::string any_digits("0000123456789");
      std::string whole = *rc::gen::container<std::string>(
          whole_digits, rc::gen::elementOf(any_digits));
      if (!whole.empty()) {
        whole[0] = *rc::gen::elementOf(std::string("123456789"));
      }
      std::string fraction = *rc::gen::container<std::string>(
          count - whole_digits, rc::gen::elementOf(any_digits));
      if (!fraction.empty()) {
        fraction.back() = *rc::gen::elementOf(std::string("123456789"));
      }
      const std::string sign =
          *rc::gen::elementOf(std::vector<std::string>{"", "-", "+"});
      const std::string leading(
          static_cast<std::size_t>(*rc::gen::inRange(0, 20)), '0');
      const std::string trailing(
          static_cast<std::size_t>(*rc::gen::inRange(0, 20)), '0');
      return sign + leading + whole + "." + fraction + trailing;
    });
  }

  // A text for the same value as the text (the same normal form), with another
  // spelling: another sign, other leading zeros, other trailing zeros, with
  // or without the point.
  rc::Gen<std::string>
  gen_respelling(const std::string& text) {
    return rc::gen::exec([text]() -> std::string {
      const std::string normal = reference_normal_form(text);
      const bool zero = normal == "0.0";
      const bool negative = normal[0] == '-';
      const auto point = normal.find('.');
      const std::string whole = strip_leading_zeros(
          normal.substr(negative ? 1 : 0, point - (negative ? 1 : 0)));
      const std::string fraction =
          strip_trailing_zeros(normal.substr(point + 1));
      const std::string sign =
          zero ? *rc::gen::elementOf(std::vector<std::string>{"", "+", "-"})
               : (negative
                      ? std::string("-")
                      : *rc::gen::elementOf(std::vector<std::string>{"", "+"}));
      const std::string leading(
          static_cast<std::size_t>(*rc::gen::inRange(0, 4)), '0');
      const std::string trailing(
          static_cast<std::size_t>(*rc::gen::inRange(0, 4)), '0');
      const std::string new_whole = leading + whole;
      const std::string new_fraction = fraction + trailing;
      const bool with_point =
          !new_fraction.empty() ? true : *rc::gen::arbitrary<bool>();
      if (!with_point) {
        return sign + (new_whole.empty() ? "0" : new_whole);
      } else if (new_whole.empty() && new_fraction.empty()) {
        return sign + "0.";
      } else {
        return sign + new_whole + "." + new_fraction;
      }
    });
  }

  // The text of a value that is not equal to the value of the text: the
  // normal form with one more digit, not zero, at the end of the fraction.
  std::string
  neighbour_of(const std::string& text, char digit) {
    const std::string normal = reference_normal_form(text);
    const bool whole_only = normal.ends_with(".0");
    return whole_only ? normal.substr(0, normal.size() - 1) + digit
                      : normal + digit;
  }

  // Texts of equal values, of values that are close, and of random values.
  struct text_pair {
    std::string a;
    std::string b;
  };

  rc::Gen<text_pair>
  gen_text_pair() {
    return rc::gen::exec([]() -> text_pair {
      const auto a = *gen_decimal_text();
      // (inRange takes small numbers while the size of the test is small;
      // resize gives each case the same chance.)
      switch (*rc::gen::resize(100, rc::gen::inRange(0, 4))) {
        case 0:
          return {a, *gen_respelling(a)};
        case 1:
          return {a, neighbour_of(
                         a, *rc::gen::elementOf(std::string("123456789")))};
        case 2: {
          // The same digits with the point moved: 10^k times the value.
          const int shift = *rc::gen::elementOf(
              std::vector<int>{-3, -2, -1, 1, 2, 3, 7, -7, 10, -10, 30});
          return {a, reference_product(a, power_of_ten_text(shift))};
        }
        default:
          return {a, *gen_decimal_text()};
      }
    });
  }

  // The digits of count characters: the first digit is 5 to 9, the others are
  // 0 to 9.  (The count is at least 1.)
  rc::Gen<std::string>
  gen_digits_with_big_lead(std::size_t count) {
    return rc::gen::exec([count]() -> std::string {
      const std::string lead =
          std::string(1, *rc::gen::elementOf(std::string("56789")));
      return lead +
             *rc::gen::container<std::string>(
                 count - 1, rc::gen::elementOf(std::string("0123456789")));
    });
  }

  // The digits of 2^(32 * limbs) - 1, computed with the school reference.
  std::string
  limb_boundary_digits(int limbs) {
    digit_text::number value = digit_text::make_number(false, "1");
    const auto base = digit_text::make_number(false, "4294967296");
    for (int i = 0; i < limbs; ++i) {
      value = digit_text::multiply(value, base);
    }
    return digit_text::subtract(value, digit_text::make_number(false, "1"))
        .digits;
  }

  // Two operands of the same sign for which the sum has a carry out of its top
  // digit or out of its top limb:
  //   0: the same count of digits, the leading digits 5 to 9, the point at
  //      the same place;
  //   1: b = 10^n - a (the sum is a one and n zeros);
  //   2: a = 2^(32 k) - 1 (all bits of k limbs are one) and b is 1, 2 or a.
  rc::Gen<text_pair>
  gen_carry_pair() {
    return rc::gen::exec([]() -> text_pair {
      const std::string sign = *rc::gen::arbitrary<bool>() ? "-" : "";
      switch (*rc::gen::resize(100, rc::gen::inRange(0, 3))) {
        case 0: {
          const auto count =
              *rc::gen::resize(100, rc::gen::inRange<std::size_t>(1, 120));
          const auto point =
              *rc::gen::resize(100, rc::gen::inRange<std::size_t>(0, count));
          const auto place = [point](std::string digits) {
            return point == 0
                       ? digits
                       : digits.substr(0, point) + "." + digits.substr(point);
          };
          return {sign + place(*gen_digits_with_big_lead(count)),
                  sign + place(*gen_digits_with_big_lead(count))};
        }
        case 1: {
          const auto count =
              *rc::gen::resize(100, rc::gen::inRange<std::size_t>(1, 120));
          const auto a = *gen_digits_with_big_lead(count);
          const auto b = digit_text::subtract(
              digit_text::make_number(false, "1" + std::string(count, '0')),
              digit_text::make_number(false, a));
          return {sign + a, sign + b.digits};
        }
        default: {
          const int limbs = *rc::gen::resize(100, rc::gen::inRange(1, 13));
          const auto a = limb_boundary_digits(limbs);
          const auto b =
              *rc::gen::elementOf(std::vector<std::string>{"1", "2", a});
          return {sign + a, sign + b};
        }
      }
    });
  }

  // The digits of the whole part of the normal form of a text, without the
  // sign.
  std::size_t
  whole_digit_count(const std::string& text) {
    const std::string normal = reference_normal_form(text);
    const auto first = normal.find_first_of("0123456789");
    return normal.find('.') - first;
  }

  void
  classify_decimal_text(const std::string& text) {
    RC_CLASSIFY(text.size() <= 30, "a short text");
    RC_CLASSIFY(text.size() > 100, "a long text");
    RC_CLASSIFY(text.find('.') != std::string::npos, "has a point");
    RC_CLASSIFY(text.starts_with('-'), "a minus sign");
    RC_CLASSIFY(text.starts_with('+'), "a plus sign");
    RC_CLASSIFY(reference_normal_form(text) == "0.0", "the value is zero");
  }

} // namespace

TEST_CASE("decimal: the parser gives the normal form of the text of the "
          "digits (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto text = *gen_decimal_text();
    classify_decimal_text(text);
    RC_LOG() << "text [" << text << "]\n";
    RC_ASSERT(xb::decimal(text).to_string() == reference_normal_form(text));
  }));
}

TEST_CASE("decimal: a product has the normal form of the product of the "
          "significands (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_decimal_text();
    const auto b = *gen_decimal_text();
    classify_decimal_text(a);
    RC_LOG() << "a [" << a << "] b [" << b << "]\n";
    RC_ASSERT((xb::decimal(a) * xb::decimal(b)).to_string() ==
              reference_product(a, b));
  }));
}

TEST_CASE("decimal: (a + b) - b == a (law)", "[decimal][property]") {
  CHECK(rc::check([] {
    const xb::decimal a(*gen_decimal_text());
    const xb::decimal b(*gen_decimal_text());
    RC_ASSERT((a + b) - b == a);
  }));
}

TEST_CASE("decimal: addition and multiplication commute (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const xb::decimal a(*gen_decimal_text());
    const xb::decimal b(*gen_decimal_text());
    RC_ASSERT(a + b == b + a);
    RC_ASSERT((a + b).to_string() == (b + a).to_string());
    RC_ASSERT(a * b == b * a);
    RC_ASSERT((a * b).to_string() == (b * a).to_string());
  }));
}

TEST_CASE("decimal: addition and multiplication are associative, and "
          "multiplication distributes over addition (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_decimal_text();
    const auto b = *gen_decimal_text();
    const auto c = *gen_decimal_text();
    classify_decimal_text(a);
    RC_CLASSIFY(xb::decimal(a).is_zero() || xb::decimal(b).is_zero() ||
                    xb::decimal(c).is_zero(),
                "an operand is zero");
    RC_LOG() << "a [" << a << "] b [" << b << "] c [" << c << "]\n";
    const xb::decimal x(a);
    const xb::decimal y(b);
    const xb::decimal z(c);

    // Each side has the normal form of the reference, so the two sides are
    // equal by the reference and not only by the code under test.
    const auto sum_left = reference_sum(reference_sum(a, b), c);
    const auto sum_right = reference_sum(a, reference_sum(b, c));
    RC_ASSERT(sum_left == sum_right);
    RC_ASSERT(((x + y) + z).to_string() == sum_left);
    RC_ASSERT((x + (y + z)).to_string() == sum_right);
    RC_ASSERT((x + y) + z == x + (y + z));

    const auto product_left = reference_product(reference_product(a, b), c);
    const auto product_right = reference_product(a, reference_product(b, c));
    RC_ASSERT(product_left == product_right);
    RC_ASSERT(((x * y) * z).to_string() == product_left);
    RC_ASSERT((x * (y * z)).to_string() == product_right);
    RC_ASSERT((x * y) * z == x * (y * z));

    const auto factored = reference_product(a, reference_sum(b, c));
    const auto expanded =
        reference_sum(reference_product(a, b), reference_product(a, c));
    RC_ASSERT(factored == expanded);
    RC_ASSERT((x * (y + z)).to_string() == factored);
    RC_ASSERT((x * y + x * z).to_string() == expanded);
    RC_ASSERT(x * (y + z) == x * y + x * z);
  }));
}

TEST_CASE("decimal: a sum has the normal form of the sum of the aligned "
          "digit texts (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_decimal_text();
    const auto b = *gen_decimal_text();
    classify_decimal_text(a);
    RC_LOG() << "a [" << a << "] b [" << b << "]\n";
    RC_ASSERT((xb::decimal(a) + xb::decimal(b)).to_string() ==
              reference_sum(a, b));
  }));
}

TEST_CASE("decimal: a sum and a product are right when the sum carries out of "
          "the top digit or the top limb (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto pair = *gen_carry_pair();
    const auto sum = reference_sum(pair.a, pair.b);
    RC_CLASSIFY(whole_digit_count(sum) > whole_digit_count(pair.a) &&
                    whole_digit_count(sum) > whole_digit_count(pair.b),
                "the sum has more digits than both operands");
    RC_CLASSIFY(pair.a.find('.') != std::string::npos, "has a point");
    RC_LOG() << "a [" << pair.a << "] b [" << pair.b << "]\n";
    RC_ASSERT((xb::decimal(pair.a) + xb::decimal(pair.b)).to_string() == sum);
    RC_ASSERT((xb::decimal(pair.b) + xb::decimal(pair.a)).to_string() == sum);
    RC_ASSERT((xb::decimal(pair.a) * xb::decimal(pair.b)).to_string() ==
              reference_product(pair.a, pair.b));
  }));
}

TEST_CASE("decimal: a text is accepted exactly when its digit count is at "
          "most the cap (law)",
          "[decimal][property][security]") {
  // The count is the digits of the whole part without its leading zeros and
  // the digits of the fraction without its trailing zeros.
  constexpr std::size_t cap = 4096;
  CHECK(rc::check([] {
    // (inRange takes small numbers while the size of the test is small;
    // resize gives each case the same chance.)
    const std::size_t count =
        *rc::gen::resize(100, rc::gen::inRange<std::size_t>(cap - 3, cap + 4));
    const auto text = *gen_text_with_digit_count(count);
    RC_CLASSIFY(count > cap, "over the cap");
    RC_CLASSIFY(count == cap, "at the cap");
    RC_CLASSIFY(count == cap + 1, "one over the cap");
    RC_CLASSIFY(text.find_first_of("-+") == 0, "a sign");
    RC_CLASSIFY(text.find('0', text.find_first_of("123456789")) <
                    text.find_last_of("123456789"),
                "a zero between the first and the last significant digit");
    const bool accepted = [&] {
      try {
        const xb::decimal parsed(text);
        return parsed.to_string() == reference_normal_form(text);
      } catch (const std::length_error&) { return false; }
    }();
    RC_ASSERT(accepted == (count <= cap));
  }));
}

TEST_CASE("decimal: trailing zeros cost almost nothing",
          "[decimal][security]") {
  const auto integral = [](std::size_t zeros) {
    return "1" + std::string(zeros, '0');
  };
  const auto with_zeros = [](std::size_t zeros) {
    return "1.5" + std::string(zeros, '0');
  };
  CHECK(xb::decimal(integral(4000)).to_string() == integral(4000) + ".0");
  CHECK(xb::decimal(with_zeros(4000)).to_string() == "1.5");

  // The trailing zeros raise the exponent; they do not go into the
  // significand.  So the work grows with the length of the text only (about
  // 8 times for 8 times the zeros).  A parser that keeps the zeros and then
  // divides them away does one division for each zero: quadratic (about 64
  // times).  The bound is near the geometric middle of 8 and 64.
  const auto parse_all = [&](std::size_t zeros, int repeats) {
    const auto a = integral(zeros);
    const auto b = with_zeros(zeros);
    return [a, b, repeats] {
      for (int i = 0; i < repeats; ++i) {
        (void)xb::decimal(a).to_string();
        (void)xb::decimal(b).to_string();
      }
    };
  };
  const double ratio =
      growth_ratio::of(parse_all(500, 2000), parse_all(4000, 2000));
  CAPTURE(ratio);
  // Measured: the fixed code gives 6.0 to 6.2 in Release and 6.1 in
  // RelWithDebInfo (with sanitizers).  The mutation gives 57 (Release):
  // the constructor keeps the zeros of the integral part and of the
  // fraction, and calls normalize().
  CHECK(ratio < 22);
}

TEST_CASE("decimal: the work for real digits is not cubic",
          "[decimal][security]") {
  const auto fractional = [](std::size_t digits) {
    return "1." + std::string(digits, '5');
  };
  CHECK(xb::decimal(fractional(4000)).to_string() == fractional(4000));
  // The parse is one pass over the limbs for each digit, and the text is one
  // pass for each digit: quadratic in the digits (about 64 times for 8 times
  // the digits).  Cubic work gives about 512 times.  The bound is near the
  // geometric middle of 64 and 512.
  const auto parse = [&](std::size_t digits, int repeats) {
    const auto text = fractional(digits);
    return [text, repeats] {
      for (int i = 0; i < repeats; ++i)
        (void)xb::decimal(text).to_string();
    };
  };
  const double ratio = growth_ratio::of(parse(500, 20), parse(4000, 20));
  CAPTURE(ratio);
  // Measured: the fixed code gives 59 to 64 in Release and 65 in
  // RelWithDebInfo on an idle machine, and up to 175 (RelWithDebInfo) on a
  // machine with 120 busy processes.  The mutation gives 375 (Release): the
  // constructor parses each prefix of the digits before the whole text.  The
  // bound 250 is above the fixed code under load and below the mutation.
  CHECK(ratio < 250);
}

TEST_CASE("decimal: a product with many trailing zeros normalizes with one "
          "pass for each zero",
          "[decimal][security]") {
  // 2^n * 5^n = 10^n: the product has n trailing zeros.
  const auto power = [](int base, int n) {
    xb::decimal value("1");
    const xb::decimal factor(std::to_string(base));
    for (int i = 0; i < n; ++i)
      value *= factor;
    return value;
  };
  const auto two = power(2, 3000);
  const auto five = power(5, 3000);
  const auto product = two * five;
  CHECK(product.to_string() == "1" + std::string(3000, '0') + ".0");
  CHECK(product == xb::decimal("1" + std::string(3000, '0')));

  // The multiplication is one step for each pair of limbs, and the
  // normalization is one pass over the limbs for each of the n zeros: both
  // quadratic in n (about 64 times for 8 times n).  A division bit by bit
  // for each zero is cubic (about 512 times).  The bound is near the
  // geometric middle of 64 and 512.
  const auto multiply = [&](int n, int repeats) {
    const auto a = power(2, n);
    const auto b = power(5, n);
    return [a, b, repeats] {
      for (int i = 0; i < repeats; ++i)
        (void)(a * b);
    };
  };
  const double ratio = growth_ratio::of(multiply(375, 20), multiply(3000, 20));
  CAPTURE(ratio);
  // Measured: the fixed code gives 56 to 63 in Release and 59 in
  // RelWithDebInfo on an idle machine, and up to 130 on a machine with 120
  // busy processes.  The mutation gives 552 (Release): normalize() tests the
  // last digit of the text of the significand for each zero.  The bound 250
  // is above the fixed code under load and below the mutation.
  CHECK(ratio < 250);
}

TEST_CASE("decimal: equal values are equal in all views (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_decimal_text();
    const auto b = *gen_respelling(a);
    classify_decimal_text(a);
    RC_CLASSIFY(a != b, "another spelling");
    RC_LOG() << "a [" << a << "] b [" << b << "]\n";
    const xb::decimal x(a);
    const xb::decimal y(b);
    RC_ASSERT(reference_normal_form(a) == reference_normal_form(b));
    RC_ASSERT(x == y);
    RC_ASSERT(std::hash<xb::decimal>{}(x) == std::hash<xb::decimal>{}(y));
    RC_ASSERT(x.to_string() == y.to_string());
    RC_ASSERT(x.to_string() == reference_normal_form(a));
    RC_ASSERT(order_of(x <=> y) == 0);
  }));
}

TEST_CASE("decimal: two values are equal exactly when their normal forms are "
          "equal (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto pair = *gen_text_pair();
    classify_decimal_text(pair.a);
    const bool same_form =
        reference_normal_form(pair.a) == reference_normal_form(pair.b);
    RC_CLASSIFY(same_form, "the normal forms are equal");
    const xb::decimal x(pair.a);
    const xb::decimal y(pair.b);
    RC_ASSERT((x == y) == same_form);
    RC_ASSERT((x.to_string() == y.to_string()) == same_form);
    RC_ASSERT(!same_form ||
              std::hash<xb::decimal>{}(x) == std::hash<xb::decimal>{}(y));
  }));
}

TEST_CASE("decimal: the order is the order of the aligned digit texts, and a "
          "total order (law)",
          "[decimal][property]") {
  CHECK(rc::check([] {
    const auto pair = *gen_text_pair();
    const auto c_text = *gen_decimal_text();
    classify_decimal_text(pair.a);
    const xb::decimal a(pair.a);
    const xb::decimal b(pair.b);
    const xb::decimal c(c_text);
    const int expected = reference_order(pair.a, pair.b);
    RC_CLASSIFY(expected < 0, "a < b");
    RC_CLASSIFY(expected == 0, "a == b");
    RC_CLASSIFY(expected > 0, "a > b");
    RC_ASSERT(order_of(a <=> b) == expected);
    // Trichotomy: exactly one of <, == and > holds.
    RC_ASSERT(int{a < b} + int{a == b} + int{a > b} == 1);
    // Antisymmetry.
    RC_ASSERT(order_of(b <=> a) == -expected);
    RC_ASSERT((a < b) == (b > a));
    RC_ASSERT((a <= b && b <= a) == (a == b));
    // The order agrees with ==.
    RC_ASSERT((order_of(a <=> b) == 0) == (a == b));
    // Transitivity.
    RC_ASSERT(!(a <= b && b <= c) || a <= c);
    RC_ASSERT(!(a >= b && b >= c) || a >= c);
    // Negation reverses the order.
    RC_ASSERT(order_of(-a <=> -b) == -expected);
    // Adding the same value keeps the order.
    RC_ASSERT(order_of((a + c) <=> (b + c)) == expected);
  }));
}

TEST_CASE("decimal: negation laws (law)", "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a_text = *gen_decimal_text();
    const auto b_text = *gen_decimal_text();
    classify_decimal_text(a_text);
    const xb::decimal a(a_text);
    const xb::decimal b(b_text);
    const xb::decimal zero;
    RC_ASSERT((-a).to_string() == reference_negation(a_text));
    RC_ASSERT(-(-a) == a);
    RC_ASSERT(a + (-a) == zero);
    RC_ASSERT((a + (-a)).to_string() == "0.0");
    RC_ASSERT(a - b == a + (-b));
    RC_ASSERT(-(a * b) == (-a) * b);
    RC_ASSERT(-(a + b) == (-a) + (-b));
    RC_ASSERT(!a.is_zero() || -a == a);
  }));
}

namespace {

  xb::decimal
  magnitude_of(const xb::decimal& d) {
    return d < xb::decimal() ? -d : d;
  }

  int
  sign_of(const xb::decimal& d) {
    return order_of(d <=> xb::decimal());
  }

} // namespace

TEST_CASE("decimal: division laws (law)", "[decimal][property]") {
  CHECK(rc::check([] {
    const auto a_text = *gen_decimal_text();
    const auto b_text = *gen_decimal_text();
    const xb::decimal a(a_text);
    const xb::decimal b(b_text);
    RC_PRE(!b.is_zero());
    classify_decimal_text(a_text);
    RC_CLASSIFY(a.is_zero(), "the dividend is zero");
    const xb::decimal one("1");
    // The quotient of an exact product is exact.
    RC_ASSERT((a * b) / b == a);
    RC_ASSERT(a / one == a);
    RC_ASSERT(b / b == one);
    RC_ASSERT(xb::decimal() / b == xb::decimal());
    // The sign.
    const auto q = a / b;
    RC_ASSERT((-a) / b == -q);
    RC_ASSERT(a / (-b) == -q);
    RC_ASSERT((-a) / (-b) == q);
    // The quotient truncates toward zero: the remainder is zero or has the
    // sign of a, and it is less than one unit of the last digit of the
    // quotient times |b|.
    const auto r = a - q * b;
    RC_ASSERT(r.is_zero() || sign_of(r) == sign_of(a));
    const int unit_exponent = reference_exponent(a_text) -
                              reference_exponent(b_text) -
                              xb::decimal::default_division_precision;
    const xb::decimal unit(power_of_ten_text(unit_exponent));
    RC_ASSERT(magnitude_of(r) < magnitude_of(b) * unit);
  }));
}

TEST_CASE("decimal: a division by zero throws", "[decimal]") {
  CHECK_THROWS_AS(xb::decimal("1") / xb::decimal("0"), std::domain_error);
  CHECK_THROWS_AS(xb::decimal() / xb::decimal("-0.00"), std::domain_error);
}

TEST_CASE("decimal: leading zeros do not count against the digit cap",
          "[decimal][security]") {
  const std::string zeros(5000, '0');
  CHECK(xb::decimal(zeros + "1").to_string() == "1.0");
  CHECK(xb::decimal("-" + zeros + "12.5").to_string() == "-12.5");
  CHECK(xb::decimal(zeros + ".5").to_string() == "0.5");
  CHECK(xb::decimal(zeros).is_zero());
  // The digits after the leading zeros still count.
  CHECK_THROWS_AS(xb::decimal("1" + std::string(4096, '0')), std::length_error);
  CHECK_NOTHROW(xb::decimal("1" + std::string(4095, '0')));
  CHECK_THROWS_AS(xb::decimal(zeros + "1" + std::string(4096, '0')),
                  std::length_error);
}

TEST_CASE("decimal: the zeros after the point count when they set the scale",
          "[decimal][security]") {
  // The zeros between the point and the first digit set the exponent.  A
  // comparison multiplies by a power of ten of this size.
  const std::string zeros(5000, '0');
  CHECK_THROWS_AS(xb::decimal("0." + zeros + "1"), std::length_error);
  CHECK_THROWS_AS(xb::decimal("-" + zeros + "." + zeros + "1"),
                  std::length_error);
  CHECK_NOTHROW(xb::decimal("0." + std::string(4000, '0') + "1"));
}

TEST_CASE("decimal: the zeros at the end of the fraction do not count",
          "[decimal][security]") {
  const std::string zeros(5000, '0');
  CHECK(xb::decimal("1.5" + zeros) == xb::decimal("1.5"));
  CHECK(xb::decimal("1.5" + zeros).to_string() == "1.5");
  CHECK(xb::decimal("0." + zeros).is_zero());
  CHECK_THROWS_AS(xb::decimal("-0." + zeros + "5" + zeros), std::length_error);
}
