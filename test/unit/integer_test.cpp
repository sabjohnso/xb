#include <xb/integer.hpp>

#include "digit_text.hpp"
#include "growth_ratio.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <cmath>
#include <compare>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

TEST_CASE("integer rejects digit strings beyond the configured cap",
          "[integer][security][DoS]") {
  // Bounded-precision parser: hostile input must not allocate
  // arbitrarily-large limb vectors. The cap is conservatively large
  // (4096 decimal digits ≈ a 13 600-bit number) so legitimate XSD
  // values are unaffected.
  std::string huge(8000, '1');
  REQUIRE_THROWS_AS(xb::integer{huge}, std::length_error);
}

TEST_CASE("integer accepts strings up to the configured digit cap",
          "[integer][security]") {
  std::string at_cap(4096, '9');
  REQUIRE_NOTHROW(xb::integer{at_cap});
}

TEST_CASE("integer default construction is zero", "[integer]") {
  xb::integer i;
  CHECK(i.is_zero());
  CHECK(i.to_string() == "0");
}

TEST_CASE("integer construction from int64_t", "[integer]") {
  SECTION("zero") {
    xb::integer i(int64_t{0});
    CHECK(i.is_zero());
    CHECK(i.to_string() == "0");
    CHECK(i.sign() == xb::integer::sign_type::positive);
  }
  SECTION("small positive") {
    xb::integer i(int64_t{42});
    CHECK_FALSE(i.is_zero());
    CHECK(i.to_string() == "42");
    CHECK(i.sign() == xb::integer::sign_type::positive);
  }
  SECTION("small negative") {
    xb::integer i(int64_t{-42});
    CHECK(i.to_string() == "-42");
    CHECK(i.sign() == xb::integer::sign_type::negative);
  }
  SECTION("max int64") {
    xb::integer i(INT64_MAX);
    CHECK(i.to_string() == "9223372036854775807");
  }
  SECTION("min int64") {
    xb::integer i(INT64_MIN);
    CHECK(i.to_string() == "-9223372036854775808");
  }
  SECTION("value fitting in one limb") {
    xb::integer i(int64_t{4294967295}); // UINT32_MAX
    CHECK(i.to_string() == "4294967295");
  }
  SECTION("value requiring two limbs") {
    xb::integer i(int64_t{4294967296}); // UINT32_MAX + 1
    CHECK(i.to_string() == "4294967296");
  }
}

TEST_CASE("integer construction from uint64_t", "[integer]") {
  SECTION("zero") {
    xb::integer i(uint64_t{0});
    CHECK(i.is_zero());
    CHECK(i.to_string() == "0");
  }
  SECTION("small value") {
    xb::integer i(uint64_t{123});
    CHECK(i.to_string() == "123");
  }
  SECTION("UINT64_MAX requires two limbs") {
    xb::integer i(UINT64_MAX);
    CHECK(i.to_string() == "18446744073709551615");
  }
  SECTION("uint64 always positive") {
    xb::integer i(uint64_t{42});
    CHECK(i.sign() == xb::integer::sign_type::positive);
  }
}

TEST_CASE("integer construction from string", "[integer]") {
  SECTION("zero") {
    xb::integer i("0");
    CHECK(i.is_zero());
    CHECK(i.to_string() == "0");
  }
  SECTION("positive") {
    xb::integer i("12345");
    CHECK(i.to_string() == "12345");
  }
  SECTION("negative") {
    xb::integer i("-67890");
    CHECK(i.to_string() == "-67890");
  }
  SECTION("leading zeros stripped") {
    xb::integer i("00042");
    CHECK(i.to_string() == "42");
  }
  SECTION("negative with leading zeros") {
    xb::integer i("-00042");
    CHECK(i.to_string() == "-42");
  }
  SECTION("negative zero normalizes to positive zero") {
    xb::integer i("-0");
    CHECK(i.is_zero());
    CHECK(i.to_string() == "0");
    CHECK(i.sign() == xb::integer::sign_type::positive);
  }
  SECTION("large number (100+ digits)") {
    std::string big(120, '9');
    xb::integer i(big);
    CHECK(i.to_string() == big);
  }
  SECTION("plus sign allowed") {
    xb::integer i("+42");
    CHECK(i.to_string() == "42");
  }
}

TEST_CASE("integer construction from invalid string throws", "[integer]") {
  CHECK_THROWS_AS(xb::integer(""), std::invalid_argument);
  CHECK_THROWS_AS(xb::integer("abc"), std::invalid_argument);
  CHECK_THROWS_AS(xb::integer("-"), std::invalid_argument);
  CHECK_THROWS_AS(xb::integer("+"), std::invalid_argument);
  CHECK_THROWS_AS(xb::integer("12.34"), std::invalid_argument);
  CHECK_THROWS_AS(xb::integer("12 34"), std::invalid_argument);
}

TEST_CASE("integer equality", "[integer]") {
  CHECK(xb::integer(int64_t{0}) == xb::integer(int64_t{0}));
  CHECK(xb::integer(int64_t{42}) == xb::integer("42"));
  CHECK_FALSE(xb::integer(int64_t{42}) == xb::integer(int64_t{43}));
  CHECK_FALSE(xb::integer(int64_t{42}) == xb::integer(int64_t{-42}));
  CHECK(xb::integer(UINT64_MAX) == xb::integer("18446744073709551615"));
}

TEST_CASE("integer comparison", "[integer]") {
  SECTION("same sign, different magnitude") {
    CHECK(xb::integer(int64_t{1}) < xb::integer(int64_t{2}));
    CHECK(xb::integer(int64_t{2}) > xb::integer(int64_t{1}));
    CHECK(xb::integer(int64_t{-2}) < xb::integer(int64_t{-1}));
    CHECK(xb::integer(int64_t{-1}) > xb::integer(int64_t{-2}));
  }
  SECTION("different signs") {
    CHECK(xb::integer(int64_t{-1}) < xb::integer(int64_t{1}));
    CHECK(xb::integer(int64_t{1}) > xb::integer(int64_t{-1}));
  }
  SECTION("zero comparisons") {
    CHECK(xb::integer(int64_t{0}) <= xb::integer(int64_t{0}));
    CHECK(xb::integer(int64_t{0}) >= xb::integer(int64_t{0}));
    CHECK(xb::integer(int64_t{-1}) < xb::integer(int64_t{0}));
    CHECK(xb::integer(int64_t{0}) < xb::integer(int64_t{1}));
  }
  SECTION("different number of limbs") {
    xb::integer small(int64_t{1});
    xb::integer big(UINT64_MAX);
    CHECK(small < big);
    CHECK(big > small);
  }
  SECTION("spaceship returns strong_ordering") {
    auto cmp = xb::integer(int64_t{5}) <=> xb::integer(int64_t{10});
    CHECK(cmp == std::strong_ordering::less);
  }
}

TEST_CASE("integer copy semantics", "[integer]") {
  xb::integer original(int64_t{123456789});
  xb::integer copied = original;
  CHECK(copied == original);
  CHECK(copied.to_string() == "123456789");
}

TEST_CASE("integer move semantics", "[integer]") {
  xb::integer source(int64_t{123456789});
  xb::integer moved = std::move(source);
  CHECK(moved.to_string() == "123456789");
}

TEST_CASE("integer unary negation", "[integer]") {
  SECTION("negate positive") {
    xb::integer i(int64_t{42});
    xb::integer neg = -i;
    CHECK(neg.to_string() == "-42");
  }
  SECTION("negate negative") {
    xb::integer i(int64_t{-42});
    xb::integer pos = -i;
    CHECK(pos.to_string() == "42");
  }
  SECTION("negate zero stays positive zero") {
    xb::integer i;
    xb::integer neg = -i;
    CHECK(neg.is_zero());
    CHECK(neg.sign() == xb::integer::sign_type::positive);
  }
  SECTION("unary plus is identity") {
    xb::integer i(int64_t{42});
    xb::integer same = +i;
    CHECK(same == i);
  }
}

TEST_CASE("integer addition", "[integer]") {
  SECTION("zero + zero") { CHECK((xb::integer() + xb::integer()).is_zero()); }
  SECTION("zero + x = x") {
    xb::integer x(int64_t{42});
    CHECK(xb::integer() + x == x);
    CHECK(x + xb::integer() == x);
  }
  SECTION("small positive + positive") {
    CHECK(xb::integer(int64_t{3}) + xb::integer(int64_t{4}) ==
          xb::integer(int64_t{7}));
  }
  SECTION("carry across limb boundary") {
    xb::integer a(uint64_t{UINT32_MAX});
    xb::integer b(int64_t{1});
    CHECK((a + b).to_string() == "4294967296");
  }
  SECTION("positive + negative (result positive)") {
    CHECK(xb::integer(int64_t{10}) + xb::integer(int64_t{-3}) ==
          xb::integer(int64_t{7}));
  }
  SECTION("positive + negative (result negative)") {
    CHECK(xb::integer(int64_t{3}) + xb::integer(int64_t{-10}) ==
          xb::integer(int64_t{-7}));
  }
  SECTION("positive + negative (result zero)") {
    CHECK((xb::integer(int64_t{5}) + xb::integer(int64_t{-5})).is_zero());
  }
  SECTION("negative + negative") {
    CHECK(xb::integer(int64_t{-3}) + xb::integer(int64_t{-4}) ==
          xb::integer(int64_t{-7}));
  }
  SECTION("large values") {
    xb::integer a("99999999999999999999999999999");
    xb::integer b("1");
    CHECK((a + b).to_string() == "100000000000000000000000000000");
  }
}

TEST_CASE("integer subtraction", "[integer]") {
  SECTION("x - x = 0") {
    xb::integer x(int64_t{42});
    CHECK((x - x).is_zero());
  }
  SECTION("x - 0 = x") {
    xb::integer x(int64_t{42});
    CHECK(x - xb::integer() == x);
  }
  SECTION("0 - x = -x") {
    xb::integer x(int64_t{42});
    CHECK(xb::integer() - x == -x);
  }
  SECTION("positive - positive, positive result") {
    CHECK(xb::integer(int64_t{10}) - xb::integer(int64_t{3}) ==
          xb::integer(int64_t{7}));
  }
  SECTION("positive - positive, negative result") {
    CHECK(xb::integer(int64_t{3}) - xb::integer(int64_t{10}) ==
          xb::integer(int64_t{-7}));
  }
  SECTION("negative - positive") {
    CHECK(xb::integer(int64_t{-3}) - xb::integer(int64_t{4}) ==
          xb::integer(int64_t{-7}));
  }
  SECTION("borrow across limb boundary") {
    xb::integer a("4294967296"); // 2^32
    xb::integer b(int64_t{1});
    CHECK((a - b).to_string() == "4294967295");
  }
  SECTION("negative - negative") {
    CHECK(xb::integer(int64_t{-3}) - xb::integer(int64_t{-4}) ==
          xb::integer(int64_t{1}));
    CHECK(xb::integer(int64_t{-4}) - xb::integer(int64_t{-3}) ==
          xb::integer(int64_t{-1}));
  }
}

TEST_CASE("integer multiplication", "[integer]") {
  SECTION("x * 0 = 0") {
    CHECK((xb::integer(int64_t{42}) * xb::integer()).is_zero());
    CHECK((xb::integer() * xb::integer(int64_t{42})).is_zero());
  }
  SECTION("x * 1 = x") {
    xb::integer x(int64_t{42});
    CHECK(x * xb::integer(int64_t{1}) == x);
  }
  SECTION("small values") {
    CHECK(xb::integer(int64_t{6}) * xb::integer(int64_t{7}) ==
          xb::integer(int64_t{42}));
  }
  SECTION("sign: positive * negative = negative") {
    CHECK(xb::integer(int64_t{6}) * xb::integer(int64_t{-7}) ==
          xb::integer(int64_t{-42}));
  }
  SECTION("sign: negative * negative = positive") {
    CHECK(xb::integer(int64_t{-6}) * xb::integer(int64_t{-7}) ==
          xb::integer(int64_t{42}));
  }
  SECTION("cross-limb multiplication") {
    xb::integer a(uint64_t{UINT32_MAX});
    xb::integer b(uint64_t{UINT32_MAX});
    // (2^32 - 1)^2 = 2^64 - 2^33 + 1 = 18446744065119617025
    CHECK((a * b).to_string() == "18446744065119617025");
  }
  SECTION("large factorials") {
    // 20! = 2432902008176640000
    xb::integer result(int64_t{1});
    for (int64_t i = 2; i <= 20; ++i) {
      result = result * xb::integer(i);
    }
    CHECK(result.to_string() == "2432902008176640000");
  }
}

TEST_CASE("integer division", "[integer]") {
  SECTION("x / 1 = x") {
    CHECK(xb::integer(int64_t{42}) / xb::integer(int64_t{1}) ==
          xb::integer(int64_t{42}));
  }
  SECTION("0 / x = 0") {
    CHECK((xb::integer() / xb::integer(int64_t{5})).is_zero());
  }
  SECTION("exact division") {
    CHECK(xb::integer(int64_t{42}) / xb::integer(int64_t{6}) ==
          xb::integer(int64_t{7}));
  }
  SECTION("truncation toward zero: positive / positive") {
    CHECK(xb::integer(int64_t{7}) / xb::integer(int64_t{2}) ==
          xb::integer(int64_t{3}));
  }
  SECTION("truncation toward zero: negative / positive") {
    CHECK(xb::integer(int64_t{-7}) / xb::integer(int64_t{2}) ==
          xb::integer(int64_t{-3}));
  }
  SECTION("truncation toward zero: positive / negative") {
    CHECK(xb::integer(int64_t{7}) / xb::integer(int64_t{-2}) ==
          xb::integer(int64_t{-3}));
  }
  SECTION("truncation toward zero: negative / negative") {
    CHECK(xb::integer(int64_t{-7}) / xb::integer(int64_t{-2}) ==
          xb::integer(int64_t{3}));
  }
  SECTION("division by zero throws") {
    CHECK_THROWS_AS(xb::integer(int64_t{42}) / xb::integer(),
                    std::domain_error);
  }
  SECTION("large dividend, small divisor") {
    xb::integer a("100000000000000000000");
    xb::integer b(int64_t{3});
    CHECK((a / b).to_string() == "33333333333333333333");
  }
}

TEST_CASE("integer modulus", "[integer]") {
  SECTION("x % 1 = 0") {
    CHECK((xb::integer(int64_t{42}) % xb::integer(int64_t{1})).is_zero());
  }
  SECTION("basic modulus") {
    CHECK(xb::integer(int64_t{7}) % xb::integer(int64_t{3}) ==
          xb::integer(int64_t{1}));
  }
  SECTION("modulus sign follows dividend") {
    CHECK(xb::integer(int64_t{-7}) % xb::integer(int64_t{3}) ==
          xb::integer(int64_t{-1}));
    CHECK(xb::integer(int64_t{7}) % xb::integer(int64_t{-3}) ==
          xb::integer(int64_t{1}));
  }
  SECTION("modulus by zero throws") {
    CHECK_THROWS_AS(xb::integer(int64_t{42}) % xb::integer(),
                    std::domain_error);
  }
  SECTION("division identity: a == (a/b)*b + a%b") {
    xb::integer a(int64_t{12345});
    xb::integer b(int64_t{67});
    CHECK(a == (a / b) * b + a % b);

    xb::integer c(int64_t{-12345});
    CHECK(c == (c / b) * b + c % b);
  }
}

TEST_CASE("integer explicit conversion to int64_t", "[integer]") {
  SECTION("zero") { CHECK(static_cast<int64_t>(xb::integer()) == 0); }
  SECTION("positive fits") {
    CHECK(static_cast<int64_t>(xb::integer(int64_t{42})) == 42);
  }
  SECTION("negative fits") {
    CHECK(static_cast<int64_t>(xb::integer(int64_t{-42})) == -42);
  }
  SECTION("INT64_MAX") {
    CHECK(static_cast<int64_t>(xb::integer(INT64_MAX)) == INT64_MAX);
  }
  SECTION("INT64_MIN") {
    CHECK(static_cast<int64_t>(xb::integer(INT64_MIN)) == INT64_MIN);
  }
  SECTION("overflow throws") {
    CHECK_THROWS_AS(static_cast<int64_t>(xb::integer(UINT64_MAX)),
                    std::overflow_error);
    xb::integer too_big("9223372036854775808"); // INT64_MAX + 1
    CHECK_THROWS_AS(static_cast<int64_t>(too_big), std::overflow_error);
  }
}

TEST_CASE("integer explicit conversion to uint64_t", "[integer]") {
  SECTION("zero") { CHECK(static_cast<uint64_t>(xb::integer()) == 0); }
  SECTION("positive fits") {
    CHECK(static_cast<uint64_t>(xb::integer(uint64_t{42})) == 42);
  }
  SECTION("UINT64_MAX") {
    CHECK(static_cast<uint64_t>(xb::integer(UINT64_MAX)) == UINT64_MAX);
  }
  SECTION("negative throws") {
    CHECK_THROWS_AS(static_cast<uint64_t>(xb::integer(int64_t{-1})),
                    std::overflow_error);
  }
  SECTION("too large throws") {
    xb::integer too_big("18446744073709551616"); // UINT64_MAX + 1
    CHECK_THROWS_AS(static_cast<uint64_t>(too_big), std::overflow_error);
  }
}

TEST_CASE("integer explicit conversion to double", "[integer]") {
  SECTION("zero") { CHECK(static_cast<double>(xb::integer()) == 0.0); }
  SECTION("small value is exact") {
    CHECK(static_cast<double>(xb::integer(int64_t{42})) == 42.0);
  }
  SECTION("negative") {
    CHECK(static_cast<double>(xb::integer(int64_t{-42})) == -42.0);
  }
  SECTION("large value is approximate") {
    xb::integer big("123456789012345678901234567890");
    double d = static_cast<double>(big);
    CHECK(d > 0);
    CHECK(std::abs(d - 1.2345678901234568e29) / 1.2345678901234568e29 < 1e-10);
  }
}

TEST_CASE("integer stream output", "[integer]") {
  xb::integer i(int64_t{-12345});
  std::ostringstream os;
  os << i;
  CHECK(os.str() == "-12345");
}

TEST_CASE("integer hash", "[integer]") {
  SECTION("equal values hash equal") {
    std::hash<xb::integer> hasher;
    CHECK(hasher(xb::integer(int64_t{42})) == hasher(xb::integer("42")));
  }
  SECTION("usable as unordered_map key") {
    std::unordered_map<xb::integer, int> map;
    map[xb::integer(int64_t{42})] = 1;
    map[xb::integer(int64_t{-99})] = 2;
    CHECK(map.at(xb::integer("42")) == 1);
    CHECK(map.at(xb::integer("-99")) == 2);
  }
}

TEST_CASE("integer compound assignment", "[integer]") {
  xb::integer a(int64_t{10});
  a += xb::integer(int64_t{5});
  CHECK(a == xb::integer(int64_t{15}));

  a -= xb::integer(int64_t{3});
  CHECK(a == xb::integer(int64_t{12}));

  a *= xb::integer(int64_t{2});
  CHECK(a == xb::integer(int64_t{24}));

  a /= xb::integer(int64_t{4});
  CHECK(a == xb::integer(int64_t{6}));

  a %= xb::integer(int64_t{4});
  CHECK(a == xb::integer(int64_t{2}));
}

TEST_CASE("integer string round-trip", "[integer]") {
  auto roundtrip = [](int64_t v) {
    xb::integer original(v);
    xb::integer from_string(original.to_string());
    return from_string == original;
  };

  CHECK(roundtrip(0));
  CHECK(roundtrip(1));
  CHECK(roundtrip(-1));
  CHECK(roundtrip(INT64_MAX));
  CHECK(roundtrip(INT64_MIN));
  CHECK(roundtrip(42));
  CHECK(roundtrip(-42));

  // Large value round-trip.
  std::string big(200, '9');
  xb::integer from_big(big);
  CHECK(xb::integer(from_big.to_string()) == from_big);
}

// -- Division: the laws, the reference for 10, and the cost -------------------
//
// Laws:
//   - For b != 0: (a / b) * b + (a % b) == a, |a % b| < |b|, and a nonzero
//     remainder has the sign of a.  This holds for a divisor of one limb
//     (the fast path) and for a divisor of more limbs.
//   - Division by 10 equals the division on the text of the digits: the
//     quotient is the text without its last digit, and the remainder is
//     that digit.  (This is the simple reference for the single-limb path.)
//   - Leading zeros do not count against the digit cap.

namespace {

  rc::Gen<std::string>
  gen_digit_string(std::size_t most) {
    return rc::gen::mapcat(
        rc::gen::inRange<std::size_t>(1, most + 1), [](std::size_t count) {
          return rc::gen::container<std::string>(
              count, rc::gen::elementOf(std::string("0123456789")));
        });
  }

  rc::Gen<xb::integer>
  gen_integer(std::size_t most_digits) {
    return rc::gen::exec([most_digits] {
      const auto digits = *gen_digit_string(most_digits);
      const bool negative = *rc::gen::arbitrary<bool>();
      return xb::integer((negative ? "-" : "") + digits);
    });
  }

  bool
  is_negative(const xb::integer& i) {
    return i.sign() == xb::integer::sign_type::negative;
  }

  xb::integer
  magnitude(const xb::integer& i) {
    return is_negative(i) ? -i : i;
  }

  void
  check_division_law(const xb::integer& a, const xb::integer& b) {
    const auto q = a / b;
    const auto r = a % b;
    RC_ASSERT(q * b + r == a);
    RC_ASSERT(magnitude(r) < magnitude(b));
    RC_ASSERT(r.is_zero() || is_negative(r) == is_negative(a));
  }

} // namespace

TEST_CASE("integer: division law with a divisor of one limb",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_integer(120);
    const auto b = *gen_integer(9); // below 2^32 in magnitude
    RC_PRE(!b.is_zero());
    check_division_law(a, b);
  }));
}

namespace {

  const xb::integer
  limb_base(int64_t{4294967296}); // 2^32

  // A divisor of one limb, with the edges of the limb: 1, 2, 10, 2^31 and
  // 2^32 - 1 are likely.
  rc::Gen<xb::integer>
  gen_limb_divisor() {
    return rc::gen::map(
        rc::gen::oneOf(rc::gen::elementOf(std::vector<std::uint32_t>{
                           1u, 2u, 10u, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFEu,
                           0xFFFFFFFFu}),
                       rc::gen::inRange<std::uint32_t>(1u, 0xFFFFFFFFu)),
        [](std::uint32_t v) { return xb::integer(static_cast<int64_t>(v)); });
  }

  // A dividend near a power of the limb base: 2^(32k) plus or minus a small
  // number, with a random sign.  The carry between the limbs shows here.
  rc::Gen<xb::integer>
  gen_limb_edge_dividend() {
    return rc::gen::exec([] {
      xb::integer value(int64_t{1});
      const int limbs = *rc::gen::inRange(0, 6);
      for (int i = 0; i < limbs; ++i) {
        value = value * limb_base;
      }
      const auto offset = static_cast<int64_t>(*rc::gen::inRange(-3, 4));
      value = value + xb::integer(offset);
      return *rc::gen::arbitrary<bool>() ? -value : value;
    });
  }

} // namespace

TEST_CASE("integer: division law with a divisor of one limb up to 2^32 - 1 "
          "and a dividend at the edge of a limb",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *rc::gen::oneOf(gen_limb_edge_dividend(), gen_integer(120));
    const auto b = *gen_limb_divisor();
    check_division_law(a, b);
  }));
}

TEST_CASE("integer: scaling both operands by 2^32 scales the remainder only "
          "(the divisor of two limbs takes the bitwise path)",
          "[integer][property]") {
  // (a * B) / (b * B) == a / b and (a * B) % (b * B) == (a % b) * B.  The
  // divisor b * B has two limbs or more, so the single-limb path does not
  // run.  The one-limb result is the reference.
  CHECK(rc::check([] {
    const auto a = *rc::gen::oneOf(gen_limb_edge_dividend(), gen_integer(60));
    const auto b = *rc::gen::oneOf(gen_limb_divisor(), gen_integer(30));
    RC_PRE(!b.is_zero());
    RC_ASSERT((a * limb_base) / (b * limb_base) == a / b);
    RC_ASSERT((a * limb_base) % (b * limb_base) == (a % b) * limb_base);
  }));
}

TEST_CASE("integer: division law with a divisor of more limbs",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_integer(120);
    const auto b = *gen_integer(60);
    RC_PRE(!b.is_zero());
    check_division_law(a, b);
  }));
}

TEST_CASE("integer: division by 10 equals the division of the digit text",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_integer(150);
    const auto text = magnitude(a).to_string();
    const auto expected_quotient =
        text.size() == 1 ? std::string("0") : text.substr(0, text.size() - 1);
    const auto expected_remainder = text.substr(text.size() - 1);
    const xb::integer ten(int64_t{10});
    const auto quotient = (a / ten).to_string();
    const auto remainder = (a % ten).to_string();
    const bool negative = is_negative(a);
    const auto signed_text = [negative](const std::string& digits) {
      return negative && digits != "0" ? "-" + digits : digits;
    };
    RC_ASSERT(quotient == signed_text(expected_quotient));
    RC_ASSERT(remainder == signed_text(expected_remainder));
  }));
}

TEST_CASE("integer: many divisions of a long value by 10 do one pass over the "
          "limbs each",
          "[integer][security]") {
  const xb::integer ten(int64_t{10});
  const auto long_value = [](std::size_t digits) {
    return xb::integer("7" + std::string(digits - 1, '3'));
  };
  constexpr std::size_t divisions = 100;
  auto value = long_value(4001);
  for (std::size_t i = 0; i < divisions; ++i)
    value = value / ten;
  CHECK(value.to_string() == "7" + std::string(4001 - divisions - 1, '3'));

  // A division by a divisor of one limb is one pass over the limbs of the
  // dividend: linear in the digits (about 8 times for 8 times the digits).
  // A division that does work over all the limbs of the quotient for each
  // limb is quadratic (about 64 times).  The bound is near the geometric
  // middle of 8 and 64.  This test does not catch a division bit by bit: with
  // a divisor of one limb it is linear too.
  const auto divide = [&](std::size_t digits, int repeats) {
    const auto start = long_value(digits);
    return [start, ten, repeats] {
      for (int r = 0; r < repeats; ++r) {
        auto v = start;
        for (std::size_t i = 0; i < divisions; ++i)
          v = v / ten;
      }
    };
  };
  const double ratio = growth_ratio::of(divide(501, 1000), divide(4001, 1000));
  CAPTURE(ratio);
  // Measured: the fixed code gives 9.4 in Release and 8.6 in RelWithDebInfo.
  // On a machine with 120 busy processes it gives 2.4 to 9.4 in both.
  // The mutation gives 74 (Release): magnitude_divmod_limb finds the
  // remainder of each limb again with a pass over all the higher limbs.  (A
  // quotient that grows by an insert at the front gives only 10: the move of
  // the limbs is too cheap, so that mutation is not caught.)
  CHECK(ratio < 22);
}

TEST_CASE("integer: the digit text reference agrees with 128-bit arithmetic",
          "[integer]") {
  // The reference of the laws must be right itself.
  const auto text = [](unsigned __int128 value) {
    std::string out;
    for (; value != 0; value /= 10) {
      out.insert(out.begin(),
                 static_cast<char>('0' + static_cast<int>(value % 10)));
    }
    return out.empty() ? std::string("0") : out;
  };
  const std::vector<std::uint64_t> samples = {0,
                                              1,
                                              9,
                                              10,
                                              99,
                                              100,
                                              4294967295,
                                              4294967296,
                                              4294967297,
                                              99999999999,
                                              UINT64_MAX,
                                              UINT64_MAX - 1,
                                              1000000000000000000ULL};
  for (const auto a : samples) {
    for (const auto b : samples) {
      const auto da = digit_text::make_number(false, text(a));
      const auto db = digit_text::make_number(false, text(b));
      CHECK(digit_text::add(da, db).digits ==
            text(static_cast<unsigned __int128>(a) + b));
      CHECK(digit_text::multiply(da, db).digits ==
            text(static_cast<unsigned __int128>(a) * b));
      const auto difference = digit_text::subtract(da, db);
      CHECK(difference.negative == (a < b));
      CHECK(difference.digits == text(a < b ? b - a : a - b));
      CHECK(digit_text::compare(da, db) == (a < b ? -1 : (a > b ? 1 : 0)));
    }
  }
}

TEST_CASE("integer: leading zeros do not count against the digit cap",
          "[integer][security]") {
  const std::string zeros(5000, '0');
  CHECK(xb::integer(zeros + "42") == xb::integer(int64_t{42}));
  CHECK(xb::integer("-" + zeros + "42") == xb::integer(int64_t{-42}));
  CHECK(xb::integer(zeros).is_zero());
  CHECK_THROWS_AS(xb::integer("1" + std::string(4096, '0')), std::length_error);
  CHECK_NOTHROW(xb::integer("1" + std::string(4095, '0')));
}

// -- The ring laws, against a reference that does not use xb::integer --------
//
// The reference is digit_text.hpp (school arithmetic on the text of the
// digits) for values of any length, and __int128 for the values of int64_t.
//
// Laws:
//   - Reference: for each pair a, b, the text of a + b, a - b, a * b and the
//     order of a and b equal the reference.  For b != 0 the quotient and the
//     remainder of int64_t values equal the __int128 quotient and remainder
//     (the quotient truncates toward zero).
//   - Ring: + and * commute and are associative; * distributes over +;
//     (a + b) - b == a; a - a == 0; a + 0 == a; a * 1 == a; a * 0 == 0;
//     -(-a) == a; a + (-a) == 0; -(a * b) == a * (-b).
//   - Hash: equal values have equal hashes, whatever the spelling of the text
//     or the way of the arithmetic that made them (x == y implies
//     hash(x) == hash(y)).
//   - Normal form of the parser: the text of a number is the sign (only for
//     a number that is not zero), then the digits without leading zeros.  A
//     leading '+' and a "-0" do not stay.  to_string(integer(text)) is this
//     normal form, and parsing it again gives the same number (round trip).
//   - Cap: a text is accepted exactly when its digits after the leading zeros
//     are at most 4096.

namespace {

  __extension__ typedef __int128 int128;
  __extension__ typedef unsigned __int128 uint128;

  std::string
  int128_text(int128 value) {
    const bool negative = value < 0;
    uint128 rest = negative ? uint128{0} - static_cast<uint128>(value)
                            : static_cast<uint128>(value);
    std::string digits;
    do {
      digits.push_back(static_cast<char>('0' + static_cast<int>(rest % 10)));
      rest /= 10;
    } while (rest != 0);
    if (negative) { digits.push_back('-'); }
    return std::string(digits.rbegin(), digits.rend());
  }

  int
  order_of(const std::strong_ordering order) {
    return order < 0 ? -1 : (order > 0 ? 1 : 0);
  }

  // int64_t values with the edges: zero, the limits, the limb base.
  rc::Gen<std::int64_t>
  gen_int64() {
    return rc::gen::oneOf(
        rc::gen::arbitrary<std::int64_t>(),
        rc::gen::inRange<std::int64_t>(-1000, 1001),
        rc::gen::elementOf(std::vector<std::int64_t>{
            INT64_MIN, INT64_MIN + 1, INT64_MAX, INT64_MAX - 1, 0, 1, -1,
            2147483647, 2147483648, -2147483648, 4294967295, 4294967296,
            -4294967296, 4294967297, -4294967295}));
  }

  // A sign (maybe none, maybe '+'), zeros, and digits with many zeros inside.
  rc::Gen<std::string>
  gen_integer_text(std::size_t most_digits) {
    return rc::gen::exec([most_digits]() -> std::string {
      const std::string sign =
          *rc::gen::elementOf(std::vector<std::string>{"", "", "-", "+"});
      // (inRange takes small numbers while the size of the test is small;
      // resize gives each case the same chance.)
      const std::string zeros(static_cast<std::size_t>(*rc::gen::resize(
                                  100, rc::gen::inRange(0, 4))),
                              '0');
      const auto count = *rc::gen::resize(
          100, rc::gen::inRange<std::size_t>(1, most_digits + 1));
      const auto digits = *rc::gen::container<std::string>(
          count, rc::gen::elementOf(std::string("0000123456789")));
      return sign + zeros + digits;
    });
  }

  // 2^(32k) plus or minus a small number, with a random sign.  The text is
  // computed with the reference, so the carry between limbs shows here.
  rc::Gen<std::string>
  gen_limb_edge_text() {
    return rc::gen::exec([]() -> std::string {
      digit_text::number value = digit_text::make_number(false, "1");
      const auto limbs = *rc::gen::inRange(0, 6);
      for (int i = 0; i < limbs; ++i) {
        value = digit_text::multiply(
            value, digit_text::make_number(false, "4294967296"));
      }
      const auto offset = *rc::gen::inRange(-3, 4);
      value = digit_text::add(
          value, digit_text::make_number(offset < 0,
                                         std::to_string(std::abs(offset))));
      return digit_text::format_number(
          *rc::gen::arbitrary<bool>() ? digit_text::negate(value) : value);
    });
  }

  rc::Gen<std::string>
  gen_any_integer_text() {
    return rc::gen::oneOf(gen_integer_text(10), gen_integer_text(120),
                          gen_limb_edge_text(),
                          rc::gen::elementOf(std::vector<std::string>{
                              "0", "-0", "+0", "000", "-000", "+00"}));
  }

  void
  classify_operands(const std::string& a, const std::string& b) {
    const auto na = digit_text::parse_number(a);
    const auto nb = digit_text::parse_number(b);
    RC_CLASSIFY(na.digits == "0" || nb.digits == "0", "an operand is zero");
    RC_CLASSIFY(na.negative != nb.negative, "the signs differ");
    RC_CLASSIFY(na.negative && nb.negative, "both operands are negative");
    RC_CLASSIFY(na.digits.size() > 20 || nb.digits.size() > 20,
                "an operand has more than 64 bits");
    RC_CLASSIFY(na.digits.size() > 97 || nb.digits.size() > 97,
                "an operand has more than 10 limbs");
    RC_CLASSIFY(a.find('+') == 0 || b.find('+') == 0, "a leading plus sign");
  }

} // namespace

TEST_CASE("integer: +, -, *, order, / and % of int64_t values equal the "
          "__int128 reference (law)",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_int64();
    const auto b = *gen_int64();
    RC_CLASSIFY(a == 0 || b == 0, "an operand is zero");
    RC_CLASSIFY((a < 0) != (b < 0), "the signs differ");
    RC_CLASSIFY(a == INT64_MIN || b == INT64_MIN || a == INT64_MAX ||
                    b == INT64_MAX,
                "an operand is a limit of int64_t");
    const xb::integer x(a);
    const xb::integer y(b);
    const int128 wide_a = a;
    const int128 wide_b = b;
    RC_ASSERT((x + y).to_string() == int128_text(wide_a + wide_b));
    RC_ASSERT((x - y).to_string() == int128_text(wide_a - wide_b));
    RC_ASSERT((x * y).to_string() == int128_text(wide_a * wide_b));
    RC_ASSERT(order_of(x <=> y) ==
              (wide_a < wide_b ? -1 : (wide_a > wide_b ? 1 : 0)));
    if (b != 0) {
      RC_ASSERT((x / y).to_string() == int128_text(wide_a / wide_b));
      RC_ASSERT((x % y).to_string() == int128_text(wide_a % wide_b));
    }
  }));
}

TEST_CASE("integer: +, -, * and the order of long values equal the digit-text "
          "reference (law)",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_any_integer_text();
    const auto b = *gen_any_integer_text();
    classify_operands(a, b);
    const auto na = digit_text::parse_number(a);
    const auto nb = digit_text::parse_number(b);
    const xb::integer x(a);
    const xb::integer y(b);
    RC_ASSERT((x + y).to_string() ==
              digit_text::format_number(digit_text::add(na, nb)));
    RC_ASSERT((x - y).to_string() ==
              digit_text::format_number(digit_text::subtract(na, nb)));
    RC_ASSERT((x * y).to_string() ==
              digit_text::format_number(digit_text::multiply(na, nb)));
    RC_ASSERT(order_of(x <=> y) == digit_text::compare(na, nb));
  }));
}

TEST_CASE("integer: the ring laws hold (law)", "[integer][property]") {
  CHECK(rc::check([] {
    const xb::integer a(*gen_any_integer_text());
    const xb::integer b(*gen_any_integer_text());
    const xb::integer c(*gen_any_integer_text());
    const xb::integer zero;
    const xb::integer one(int64_t{1});
    RC_CLASSIFY(a.is_zero() || b.is_zero() || c.is_zero(),
                "an operand is zero");
    RC_CLASSIFY(a == b, "two operands are equal");
    RC_ASSERT(a + b == b + a);
    RC_ASSERT(a * b == b * a);
    RC_ASSERT((a + b) + c == a + (b + c));
    RC_ASSERT((a * b) * c == a * (b * c));
    RC_ASSERT(a * (b + c) == a * b + a * c);
    RC_ASSERT((a + b) - b == a);
    RC_ASSERT(a - a == zero);
    RC_ASSERT(a + zero == a);
    RC_ASSERT(a * one == a);
    RC_ASSERT(a * zero == zero);
    RC_ASSERT(-(-a) == a);
    RC_ASSERT(a + (-a) == zero);
    RC_ASSERT(-(a * b) == a * (-b));
  }));
}

TEST_CASE("integer: the parser gives the normal form of the text (law)",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto text = *gen_any_integer_text();
    RC_CLASSIFY(text.starts_with('+'), "a leading plus sign");
    RC_CLASSIFY(text.starts_with('-'), "a leading minus sign");
    RC_CLASSIFY(digit_text::parse_number(text).digits == "0",
                "the value is zero");
    RC_CLASSIFY(text.find_first_not_of("+-") != std::string::npos &&
                    text[text.find_first_not_of("+-")] == '0' &&
                    digit_text::parse_number(text).digits != "0",
                "leading zeros");
    const xb::integer parsed(text);
    const auto expected =
        digit_text::format_number(digit_text::parse_number(text));
    RC_ASSERT(parsed.to_string() == expected);
    RC_ASSERT(xb::integer(parsed.to_string()) == parsed);
    RC_ASSERT(xb::integer(parsed.to_string()).to_string() ==
              parsed.to_string());
    RC_ASSERT(parsed.is_zero() ==
              (digit_text::parse_number(text).digits == "0"));
    RC_ASSERT(!parsed.is_zero() ||
              parsed.sign() == xb::integer::sign_type::positive);
  }));
}

TEST_CASE("integer: equal values have equal hashes (law)",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto text = *gen_any_integer_text();
    const xb::integer w(*gen_any_integer_text());
    const auto respelled =
        digit_text::format_number(digit_text::parse_number(text));
    RC_CLASSIFY(digit_text::parse_number(text).digits == "0",
                "the value is zero");
    RC_CLASSIFY(text != respelled, "another spelling");
    const xb::integer x(text);
    const xb::integer same_value[] = {xb::integer(respelled), (x + w) - w,
                                      -(-x), xb::integer() - (-x)};
    const xb::integer negated[] = {-x, xb::integer() - x};
    const std::hash<xb::integer> hasher;
    for (const auto& y : same_value) {
      RC_ASSERT(hasher(x) == hasher(y));
      RC_ASSERT(x == y);
    }
    RC_ASSERT(hasher(negated[0]) == hasher(negated[1]));
    RC_ASSERT(negated[0] == negated[1]);
  }));
}

TEST_CASE("integer: the text of an int64_t or uint64_t value is its decimal "
          "text (law)",
          "[integer][property]") {
  CHECK(rc::check([] {
    const auto signed_value = *gen_int64();
    const auto unsigned_value = *rc::gen::arbitrary<std::uint64_t>();
    RC_ASSERT(xb::integer(signed_value).to_string() ==
              std::to_string(signed_value));
    RC_ASSERT(xb::integer(unsigned_value).to_string() ==
              std::to_string(unsigned_value));
    RC_ASSERT(static_cast<std::int64_t>(xb::integer(signed_value)) ==
              signed_value);
    RC_ASSERT(static_cast<std::uint64_t>(xb::integer(unsigned_value)) ==
              unsigned_value);
  }));
}

TEST_CASE("integer: a text is accepted exactly when its digits after the "
          "leading zeros are at most the cap (law)",
          "[integer][property][security]") {
  constexpr std::size_t cap = 4096;
  CHECK(rc::check([] {
    // (inRange takes small numbers while the size of the test is small;
    // resize gives each case the same chance.)
    const std::size_t count =
        *rc::gen::resize(100, rc::gen::inRange<std::size_t>(cap - 3, cap + 4));
    const std::string sign =
        *rc::gen::elementOf(std::vector<std::string>{"", "-", "+"});
    const std::string zeros(static_cast<std::size_t>(
                                *rc::gen::resize(100, rc::gen::inRange(0, 30))),
                            '0');
    RC_CLASSIFY(count > cap, "over the cap");
    RC_CLASSIFY(count == cap, "at the cap");
    RC_CLASSIFY(count == cap + 1, "one over the cap");
    // The first digit is not zero; the digits after it can be anything.
    const std::string first =
        std::string(1, *rc::gen::elementOf(std::string("123456789")));
    const std::string rest = *rc::gen::container<std::string>(
        count - 1, rc::gen::elementOf(std::string("0000123456789")));
    const std::string text = sign + zeros + first + rest;
    RC_CLASSIFY(rest.find('0') != std::string::npos, "an interior zero");
    RC_CLASSIFY(sign == "-", "a minus sign");
    const bool accepted = [&] {
      try {
        const xb::integer parsed(text);
        return parsed.to_string().size() == count + (sign == "-" ? 1u : 0u);
      } catch (const std::length_error&) { return false; }
    }();
    RC_ASSERT(accepted == (count <= cap));
  }));
}
