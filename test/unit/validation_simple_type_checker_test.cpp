// Tests for xb::validation::simple_type_checker.
//
// The example tests state the lexical rules of the built-in types, the
// facets and the two varieties.  The property tests state the laws of the
// checker (see the file comment of simple_type_checker.hpp).  Each property
// compares the checker with a small reference that the tests hold: the
// reference does not share code with the library.

#include <xb/validation/simple_type_checker.hpp>

#include "../../src/lib/validation/pattern_matcher.hpp"
#include "../../src/lib/xml_name_ranges.hpp"
#include "../../src/lib/xml_names.hpp"
#include "../../src/lib/xsd_pattern.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using xb::facet_set;
using xb::qname;
using xb::simple_type;
using xb::simple_type_variety;
using xb::validation::compile_simple_type;
using xb::validation::is_builtin_simple_type;
using xb::validation::simple_type_checker;
using xb::validation::simple_type_options;

namespace {

  // Each property runs 300 cases unless RC_PARAMS in the environment says
  // otherwise.
  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=300", /*overwrite=*/0);
    return true;
  }();

  const std::string xs_ns = "http://www.w3.org/2001/XMLSchema";
  const std::string test_ns = "urn:t";

  // -- Helpers

  qname
  xs(const std::string& local) {
    return qname{xs_ns, local};
  }

  qname
  mine(const std::string& local) {
    return qname{test_ns, local};
  }

  simple_type_checker
  builtin(const std::string& local) {
    return compile_simple_type(xb::schema_set{}, xs(local));
  }

  bool
  ok(const simple_type_checker& c, std::string_view text) {
    return !c.check(text).has_value();
  }

  simple_type
  restriction(const std::string& name, const qname& base, facet_set facets) {
    return simple_type{mine(name), simple_type_variety::atomic, base,
                       std::move(facets)};
  }

  simple_type
  list_of(const std::string& name, const qname& item, facet_set facets = {}) {
    return simple_type{mine(name), simple_type_variety::list, qname{},
                       std::move(facets), item};
  }

  simple_type
  union_of(const std::string& name, std::vector<qname> members,
           facet_set facets = {}) {
    return simple_type{mine(name),   simple_type_variety::union_type,
                       qname{},      std::move(facets),
                       std::nullopt, std::move(members)};
  }

  xb::schema_set
  schema_of(std::vector<simple_type> types) {
    xb::schema s;
    s.set_target_namespace(test_ns);
    for (auto& t : types)
      s.add_simple_type(std::move(t));
    xb::schema_set set;
    set.add(std::move(s));
    return set;
  }

  simple_type_checker
  compile_in(std::vector<simple_type> types, const std::string& name,
             const simple_type_options& options = {}) {
    return compile_simple_type(schema_of(std::move(types)), mine(name),
                               options);
  }

  // A restriction of one built-in type with the given facets.
  simple_type_checker
  restricted(const std::string& base, facet_set facets) {
    return compile_in({restriction("r", xs(base), std::move(facets))}, "r");
  }

  void
  expect_valid(const simple_type_checker& c,
               const std::vector<std::string>& texts) {
    for (const auto& t : texts) {
      INFO("text: [" << t << "]");
      const auto reason = c.check(t);
      CHECK_FALSE(reason.has_value());
      if (reason) { INFO("reason: " << *reason); }
    }
  }

  void
  expect_invalid(const simple_type_checker& c,
                 const std::vector<std::string>& texts) {
    for (const auto& t : texts) {
      INFO("text: [" << t << "]");
      const auto reason = c.check(t);
      CHECK(reason.has_value());
      if (reason) {
        CHECK_FALSE(reason->empty());
        CHECK(reason->size() < 200);
      }
    }
  }

  void
  expect_builtin(const std::string& local,
                 const std::vector<std::string>& valid,
                 const std::vector<std::string>& invalid) {
    INFO("type: " << local);
    const auto c = builtin(local);
    expect_valid(c, valid);
    expect_invalid(c, invalid);
  }

  // The names of all built-in types of the scope.
  const std::vector<std::string> builtin_names = {"anySimpleType",
                                                  "anyAtomicType",
                                                  "string",
                                                  "normalizedString",
                                                  "token",
                                                  "language",
                                                  "Name",
                                                  "NCName",
                                                  "ID",
                                                  "IDREF",
                                                  "IDREFS",
                                                  "ENTITY",
                                                  "ENTITIES",
                                                  "NMTOKEN",
                                                  "NMTOKENS",
                                                  "QName",
                                                  "NOTATION",
                                                  "anyURI",
                                                  "boolean",
                                                  "decimal",
                                                  "integer",
                                                  "nonPositiveInteger",
                                                  "negativeInteger",
                                                  "long",
                                                  "int",
                                                  "short",
                                                  "byte",
                                                  "nonNegativeInteger",
                                                  "unsignedLong",
                                                  "unsignedInt",
                                                  "unsignedShort",
                                                  "unsignedByte",
                                                  "positiveInteger",
                                                  "float",
                                                  "double",
                                                  "duration",
                                                  "dayTimeDuration",
                                                  "yearMonthDuration",
                                                  "dateTime",
                                                  "dateTimeStamp",
                                                  "time",
                                                  "date",
                                                  "gYearMonth",
                                                  "gYear",
                                                  "gMonthDay",
                                                  "gDay",
                                                  "gMonth",
                                                  "hexBinary",
                                                  "base64Binary"};

} // namespace

// -- Examples: type lookup

TEST_CASE("simple_type_checker: built-in types are recognised",
          "[validation][simple_type]") {
  for (const auto& n : builtin_names) {
    INFO(n);
    CHECK(is_builtin_simple_type(xs(n)));
  }
  CHECK_FALSE(is_builtin_simple_type(xs("anyType")));
  CHECK_FALSE(is_builtin_simple_type(xs("nonsense")));
  CHECK_FALSE(is_builtin_simple_type(qname{"urn:other", "string"}));
  CHECK_FALSE(is_builtin_simple_type(qname{"", "string"}));
}

TEST_CASE("simple_type_checker: an unknown type is an error",
          "[validation][simple_type]") {
  CHECK_THROWS_AS(compile_simple_type(xb::schema_set{}, xs("anyType")),
                  std::invalid_argument);
  CHECK_THROWS_AS(compile_simple_type(xb::schema_set{}, mine("missing")),
                  std::invalid_argument);
  CHECK_THROWS_AS(compile_in({restriction("a", mine("nowhere"), {})}, "a"),
                  std::invalid_argument);
}

TEST_CASE("simple_type_checker: a cycle in the base types is an error",
          "[validation][simple_type]") {
  CHECK_THROWS_AS(compile_in({restriction("a", mine("b"), {}),
                              restriction("b", mine("a"), {})},
                             "a"),
                  std::invalid_argument);
  CHECK_THROWS_AS(compile_in({restriction("a", mine("a"), {})}, "a"),
                  std::invalid_argument);
  CHECK_THROWS_AS(compile_in({list_of("a", mine("a"))}, "a"),
                  std::invalid_argument);
}

TEST_CASE("simple_type_checker: a facet value that is not valid is an error",
          "[validation][simple_type]") {
  facet_set bad_bound;
  bad_bound.min_inclusive = "abc";
  CHECK_THROWS_AS(restricted("int", bad_bound), std::invalid_argument);
  facet_set bad_enum;
  bad_enum.enumeration = {"1", "x"};
  CHECK_THROWS_AS(restricted("int", bad_enum), std::invalid_argument);
  facet_set bad_pattern;
  bad_pattern.patterns = {"("};
  CHECK_THROWS_AS(restricted("string", bad_pattern), std::invalid_argument);
}

// -- Examples: string types

TEST_CASE("simple_type_checker: string types", "[validation][simple_type]") {
  expect_builtin("string", {"", "abc", "  a  b ", "\xC3\xA9"}, {});
  expect_builtin("anySimpleType", {"", "anything at all"}, {});
  expect_builtin("anyAtomicType", {"", "anything at all"}, {});
  expect_builtin("normalizedString", {"", "a b", "a\tb"}, {});
  expect_builtin("token", {"", "a b", " a  b "}, {});
  expect_builtin("language",
                 {"en", "en-US", "x-klingon", "de-CH-1996", "abcdefgh"},
                 {"", "abcdefghi", "en_US", "-en", "en-", "en--US", "1",
                  "en-abcdefghi", "a b"});
  expect_builtin("Name", {"a", "_x", ":a", "a:b", "a-b.c", "\xC3\xA9"},
                 {"", "1a", "-a", ".a", "a b", "a@"});
  expect_builtin("NCName", {"a", "_x", "a-b", "a.b", "\xC3\xA9"},
                 {"", "a:b", ":a", "1a", "-a", "a b"});
  expect_builtin("ID", {"a1", "_"}, {"1a", "a:b", ""});
  expect_builtin("IDREF", {"a1", "_"}, {"1a", "a:b", ""});
  expect_builtin("ENTITY", {"a1", "_"}, {"1a", "a:b", ""});
  expect_builtin("NMTOKEN", {"1a", "-a", ".a", "a:b", "x"},
                 {"", "a b", "a@", "a/b"});
  expect_builtin("NMTOKENS", {"a", "a b c", " a  b ", "1 2"},
                 {"", " ", "a b@", "a @"});
  expect_builtin("IDREFS", {"a b", "a"}, {"", "1a", "a 1b"});
  expect_builtin("ENTITIES", {"a b", "a"}, {"", "1a", "a 1b"});
}

TEST_CASE("simple_type_checker: QName, NOTATION and anyURI",
          "[validation][simple_type]") {
  expect_builtin("QName", {"a", "p:a", " p:a "},
                 {"", "p:", ":a", "a:b:c", "1a", "p:1a", "a b"});
  expect_builtin("NOTATION", {"a", "p:a"}, {"", "p:", "a:b:c"});
  expect_builtin(
      "anyURI",
      {"", "http://a/b?c#d", "../x", "%41", "urn:x:y", "a%2Fb", "50%"},
      {"a\x01"
       "b"});
}

TEST_CASE("simple_type_checker: whitespace rules",
          "[validation][simple_type]") {
  CHECK(builtin("string").normalize(" a\tb\n ") == " a\tb\n ");
  CHECK(builtin("normalizedString").normalize(" a\tb\r\nc ") == " a b  c ");
  CHECK(builtin("token").normalize(" a\tb\r\n  c ") == "a b c");
  CHECK(builtin("decimal").normalize("  1.5\n") == "1.5");
  CHECK(builtin("boolean").normalize("\t true ") == "true");
  CHECK(builtin("NMTOKENS").normalize("  a \n b ") == "a b");
}

// -- Examples: boolean and the numeric types

TEST_CASE("simple_type_checker: boolean", "[validation][simple_type]") {
  expect_builtin("boolean", {"true", "false", "1", "0", " true "},
                 {"", "TRUE", "True", "yes", "2", "tru", "-1", "01", "1 0"});
  const auto b = builtin("boolean");
  CHECK(b.same_value("true", "1"));
  CHECK(b.same_value("false", "0"));
  CHECK_FALSE(b.same_value("true", "false"));
  CHECK_FALSE(b.same_value("true", "yes"));
}

TEST_CASE("simple_type_checker: decimal and integer",
          "[validation][simple_type]") {
  expect_builtin("decimal",
                 {"0", "+1", "-1.5", ".5", "5.", "007", "1.50", "  3 ", "-0",
                  "123456789012345678901234567890.123456789"},
                 {"", "+", "-", ".", "1e3", "1,5", "1.2.3", "abc", "--1", "1 2",
                  "+-1", "0x10", "1.5f"});
  expect_builtin("integer",
                 {"0", "-0", "+7", "0042", "123456789012345678901234567890"},
                 {"", "1.0", "-", "+", "1e2", "1.", ".5", "a", "1 2"});
  const auto d = builtin("decimal");
  CHECK(d.same_value("1.0", "1"));
  CHECK(d.same_value("+1", "1"));
  CHECK(d.same_value("0.10", ".1"));
  CHECK(d.same_value("-0", "0"));
  CHECK(d.same_value("007.50", "7.5"));
  CHECK_FALSE(d.same_value("1", "2"));
  CHECK_FALSE(d.same_value("1", "-1"));
  CHECK_FALSE(d.same_value("1", "one"));
  CHECK_FALSE(d.same_value("one", "one"));
}

TEST_CASE("simple_type_checker: the ranges of the integer types",
          "[validation][simple_type]") {
  expect_builtin("nonPositiveInteger", {"0", "-5", "-0"}, {"1", "+1"});
  expect_builtin("negativeInteger", {"-1", "-99999999999999999999"},
                 {"0", "-0", "1"});
  expect_builtin("nonNegativeInteger", {"0", "-0", "5"}, {"-1"});
  expect_builtin("positiveInteger", {"1", "99999999999999999999"},
                 {"0", "-1", "-0"});
  expect_builtin("long", {"-9223372036854775808", "9223372036854775807"},
                 {"-9223372036854775809", "9223372036854775808"});
  expect_builtin("int", {"-2147483648", "2147483647"},
                 {"-2147483649", "2147483648"});
  expect_builtin("short", {"-32768", "32767"}, {"-32769", "32768"});
  expect_builtin("byte", {"-128", "127", "+127"}, {"-129", "128"});
  expect_builtin("unsignedLong", {"0", "18446744073709551615"},
                 {"-1", "18446744073709551616"});
  expect_builtin("unsignedInt", {"0", "4294967295"}, {"-1", "4294967296"});
  expect_builtin("unsignedShort", {"0", "65535"}, {"-1", "65536"});
  expect_builtin("unsignedByte", {"0", "255"}, {"-1", "256"});
}

TEST_CASE("simple_type_checker: float and double",
          "[validation][simple_type]") {
  for (const char* n : {"float", "double"}) {
    expect_builtin(n,
                   {"1", "-1.5e3", "INF", "-INF", "+INF", "NaN", ".5E-3", "1.",
                    "  2 ", "+0", "-0", "1e999", "1e-999", "12E+4"},
                   {"", "inf", "nan", "Inf", "1e", "e1", "+NaN", "-NaN", "0x10",
                    "1 e3", ".", "+", "1.5.2", "1,5", "1e+", "--1"});
  }
  for (const char* n : {"float", "double"}) {
    const auto c = builtin(n);
    INFO(n);
    CHECK(c.same_value("1", "1.0"));
    CHECK(c.same_value("NaN", "NaN"));
    CHECK(c.same_value("0", "-0"));
    CHECK(c.same_value("0.1", "1e-1"));
    CHECK(c.same_value("INF", "+INF"));
    CHECK_FALSE(c.same_value("INF", "-INF"));
    CHECK_FALSE(c.same_value("NaN", "1"));
    CHECK_FALSE(c.same_value("1", "2"));
  }
}

TEST_CASE(
    "simple_type_checker: the bounds of float types treat NaN as unordered",
    "[validation][simple_type]") {
  facet_set f;
  f.min_inclusive = "0";
  f.max_inclusive = "10";
  const auto c = restricted("double", f);
  expect_valid(c, {"0", "10", "5.5", "1e1", "-0"});
  expect_invalid(c, {"-0.1", "10.0001", "NaN", "INF", "-INF"});
}

// -- Examples: binary types

TEST_CASE("simple_type_checker: hexBinary", "[validation][simple_type]") {
  expect_builtin("hexBinary", {"", "0aFF", "00", " 0a "},
                 {"0", "0g", "zz", "0a FF", "abc", "0x00"});
  const auto h = builtin("hexBinary");
  CHECK(h.same_value("0aff", "0AFF"));
  CHECK_FALSE(h.same_value("0aff", "0aff00"));
}

TEST_CASE("simple_type_checker: base64Binary", "[validation][simple_type]") {
  expect_builtin(
      "base64Binary",
      {"", "QQ==", "QUI=", "QUJD", "QU JD", "QUJDRA==", "////", "Q Q = ="},
      {"QQ=", "QR==", "QUJ", "Q===", "=QQ=", "QQ==QQ==", "QUJ=", "QU*D", "QUI",
       "QQ=A"});
  const auto b = builtin("base64Binary");
  CHECK(b.same_value("QUJD", "QU JD"));
  CHECK_FALSE(b.same_value("QUJD", "QUJE"));
}

TEST_CASE("simple_type_checker: length facets of binary types count octets",
          "[validation][simple_type]") {
  facet_set two;
  two.length = 2;
  expect_valid(restricted("hexBinary", two), {"0aff", "0A0b"});
  expect_invalid(restricted("hexBinary", two), {"", "0a", "0aff00"});
  expect_valid(restricted("base64Binary", two), {"QUI=", "QU I ="});
  expect_invalid(restricted("base64Binary", two), {"", "QQ==", "QUJD"});
  facet_set range;
  range.min_length = 1;
  range.max_length = 3;
  expect_valid(restricted("base64Binary", range), {"QQ==", "QUJD"});
  expect_invalid(restricted("base64Binary", range), {"", "QUJDRA=="});
}

// -- Examples: durations and dates

TEST_CASE("simple_type_checker: duration types", "[validation][simple_type]") {
  expect_builtin("duration",
                 {"P1Y", "P1M", "P1D", "PT1H", "P1Y2M3DT4H5M6S", "-P1D", "PT0S",
                  "PT1.5S", "P0Y", "PT0.000000001S", " P1D "},
                 {"", "P", "PT", "P1YT", "1Y", "P1H", "PT1D", "P-1Y", "P1M1Y",
                  "PT1.S", "PT.5S", "P1.5D", "p1d", "P1Y2", "PT1M1H", "+P1D",
                  "--P1D"});
  expect_builtin("dayTimeDuration",
                 {"P1D", "PT1H", "-P1DT2H", "PT0S", "P0D", "PT36H"},
                 {"P1Y", "P1M", "P1Y1D", "P1M1D", "", "P", "PT"});
  expect_builtin("yearMonthDuration", {"P1Y", "P2M", "-P1Y2M", "P0M", "P25M"},
                 {"P1D", "PT1H", "P1YT1H", "P1Y1D", "", "P", "PT0S"});
  const auto d = builtin("duration");
  CHECK(d.same_value("PT24H", "P1D"));
  CHECK(d.same_value("P12M", "P1Y"));
  CHECK(d.same_value("PT0S", "P0Y"));
  CHECK(d.same_value("PT1.50S", "PT1.5S"));
  CHECK_FALSE(d.same_value("P1M", "P30D"));
  CHECK_FALSE(d.same_value("P1Y", "P365D"));
  CHECK_FALSE(d.same_value("P1D", "-P1D"));
}

TEST_CASE("simple_type_checker: the bounds of durations use the partial order",
          "[validation][simple_type]") {
  facet_set f;
  f.min_inclusive = "P1M";
  f.max_inclusive = "P1Y";
  const auto c = restricted("duration", f);
  expect_valid(c, {"P1M", "P2M", "P1Y", "P11M", "P10M20D"});
  // P20D is less than P1M in every reference month.  P30D is equal to P1M
  // in some months and greater in others, so the order is not decidable.
  expect_invalid(c, {"P20D", "P30D", "P1Y1D", "P1Y1M", "PT0S", "P13M"});
  facet_set days;
  days.min_exclusive = "PT12H";
  days.max_exclusive = "P2D";
  const auto d = restricted("dayTimeDuration", days);
  expect_valid(d, {"P1D", "PT12H1S", "PT47H"});
  expect_invalid(d, {"PT12H", "P2D", "PT47H60M", "-P1D", "PT0S"});
}

TEST_CASE("simple_type_checker: dateTime and dateTimeStamp",
          "[validation][simple_type]") {
  expect_builtin("dateTime",
                 {"2020-01-02T03:04:05", "2020-01-02T03:04:05Z",
                  "2020-01-02T03:04:05.123+05:30", "-0001-01-01T00:00:00",
                  "12345-01-01T00:00:00", "2020-01-02T24:00:00",
                  "2020-02-29T00:00:00", "2020-01-02T03:04:05-14:00",
                  "0000-01-01T00:00:00", "2020-01-02T03:04:05.123456789",
                  "2020-01-02T03:04:05.1234567890", " 2020-01-02T03:04:05 "},
                 {"2020-01-02",
                  "2020-1-2T03:04:05",
                  "2020-13-01T00:00:00",
                  "2021-02-29T00:00:00",
                  "1900-02-29T00:00:00",
                  "2020-01-02T25:00:00",
                  "2020-01-02T24:00:01",
                  "2020-01-02T03:04",
                  "2020-01-02 03:04:05",
                  "2020-01-02T03:04:05+15:00",
                  "2020-01-02T03:04:05+14:01",
                  "20-01-02T03:04:05",
                  "2020-01-02T03:04:60",
                  "2020-01-02T3:04:05",
                  "2020-01-02T03:04:05+5:00",
                  "2020-01-02T03:04:05z",
                  "2020-01-02T03:04:05.",
                  "2020-04-31T00:00:00",
                  "02020-01-02T03:04:05",
                  "2020-01-02T24:00:00.5",
                  "2020-01-02T03:04:05+05:60"});
  expect_builtin("dateTimeStamp",
                 {"2020-01-02T03:04:05Z", "2020-01-02T03:04:05+01:00"},
                 {"2020-01-02T03:04:05", "2020-01-02T03:04:05.5", ""});
  const auto c = builtin("dateTime");
  CHECK(c.same_value("2020-01-01T00:00:00Z", "2020-01-01T01:00:00+01:00"));
  CHECK(c.same_value("2020-01-02T24:00:00", "2020-01-03T00:00:00"));
  CHECK(c.same_value("2020-01-01T00:00:00.50", "2020-01-01T00:00:00.5"));
  CHECK(c.same_value("2000-01-01T00:00:00Z", "1999-12-31T23:00:00-01:00"));
  CHECK_FALSE(c.same_value("2020-01-01T00:00:00", "2020-01-01T00:00:00Z"));
  CHECK_FALSE(c.same_value("2020-01-01T00:00:00Z", "2020-01-01T00:00:01Z"));
}

TEST_CASE("simple_type_checker: time", "[validation][simple_type]") {
  expect_builtin("time",
                 {"03:04:05", "03:04:05.5Z", "24:00:00", "03:04:05-14:00",
                  "00:00:00", "23:59:59.999"},
                 {"3:04:05", "03:04", "24:00:01", "03:04:05+14:30", "25:00:00",
                  "03:60:00", "03:04:60", "", "03:04:05.", "03:04:05 Z"});
  const auto t = builtin("time");
  CHECK(t.same_value("00:00:00", "24:00:00"));
  CHECK(t.same_value("12:00:00Z", "13:00:00+01:00"));
  CHECK_FALSE(t.same_value("12:00:00", "12:00:00Z"));
}

TEST_CASE("simple_type_checker: date", "[validation][simple_type]") {
  expect_builtin("date",
                 {"2020-01-02", "2020-01-02Z", "-0044-03-15",
                  "2020-01-02+05:00", "2000-02-29", "0000-02-29", "12345-06-07",
                  "2020-12-31"},
                 {"2020-02-30", "2020-00-01", "2020-01-00", "2020-01-32",
                  "20200102", "2021-02-29", "1900-02-29", "2020-1-02", "",
                  "2020-01-02T00:00:00", "2020-01-02+14:01", "2020-04-31"});
  const auto d = builtin("date");
  CHECK(d.same_value("2020-01-02Z", "2020-01-02+00:00"));
  CHECK_FALSE(d.same_value("2020-01-02", "2020-01-03"));
  CHECK_FALSE(d.same_value("2020-01-02", "2020-01-02Z"));
}

TEST_CASE("simple_type_checker: the g types", "[validation][simple_type]") {
  expect_builtin("gYearMonth", {"2020-05", "2020-05Z", "-0001-12", "12345-01"},
                 {"2020-13", "2020-00", "2020", "2020-5", "2020-05-01", ""});
  expect_builtin("gYear",
                 {"2020", "-0001", "12345", "2020Z", "2020+01:00", "0000"},
                 {"20", "020", "2020-01", "", "+2020", "2020z"});
  expect_builtin("gMonthDay", {"--05-17", "--02-29", "--12-31Z", "--01-01"},
                 {"--02-30", "--13-01", "05-17", "--5-17", "--04-31", "--00-10",
                  "--01-00", "-05-17", ""});
  expect_builtin("gDay", {"---17", "---31", "---01Z", "---15+05:00"},
                 {"---32", "---00", "--17", "---1", "", "---17-"});
  expect_builtin("gMonth", {"--05", "--12Z", "--01+14:00"},
                 {"--13", "--00", "--5", "05", "--05--", ""});
  CHECK(builtin("gYear").same_value("2020", "2020"));
  CHECK(builtin("gYear").same_value("2020Z", "2020+00:00"));
  CHECK_FALSE(builtin("gYear").same_value("2020", "2021"));
  CHECK_FALSE(builtin("gMonth").same_value("--05", "--06"));
}

TEST_CASE("simple_type_checker: dates without a zone are unordered against "
          "dates with a zone within 14 hours",
          "[validation][simple_type]") {
  facet_set f;
  f.min_inclusive = "2020-06-01T00:00:00Z";
  const auto c = restricted("dateTime", f);
  expect_valid(c, {"2020-06-01T00:00:00Z", "2020-06-01T01:00:00+00:00",
                   "2020-06-02T00:00:01"});
  // Within 14 hours of the bound, the order is not decidable.
  expect_invalid(c, {"2020-06-01T00:00:00", "2020-06-01T10:00:00",
                     "2020-05-31T23:59:59Z", "2020-05-31T00:00:00"});

  // The edge of the 14 hours: a value that is exactly 14 hours later is not
  // yet after the bound.
  expect_valid(c, {"2020-06-01T14:00:01"});
  expect_invalid(c, {"2020-06-01T14:00:00", "2020-06-01T13:30:00"});
  facet_set upper;
  upper.max_inclusive = "2020-06-01T00:00:00Z";
  const auto u = restricted("dateTime", upper);
  expect_valid(u, {"2020-05-31T09:59:59", "2020-06-01T00:00:00+00:00"});
  expect_invalid(u, {"2020-05-31T10:00:00", "2020-05-31T11:00:00",
                     "2020-06-01T00:00:01Z"});
}

// -- Examples: facets

TEST_CASE("simple_type_checker: enumeration compares values",
          "[validation][simple_type]") {
  facet_set f;
  f.enumeration = {"1", "2.5"};
  const auto d = restricted("decimal", f);
  expect_valid(d, {"1", "1.0", "+1", "2.50", "02.5", " 1 "});
  expect_invalid(d, {"3", "2.4", "0", "", "x"});
  facet_set b;
  b.enumeration = {"true"};
  const auto bc = restricted("boolean", b);
  expect_valid(bc, {"true", "1"});
  expect_invalid(bc, {"false", "0"});
  facet_set s;
  s.enumeration = {"a", "b c"};
  const auto sc = restricted("string", s);
  expect_valid(sc, {"a", "b c"});
  expect_invalid(sc, {"A", "b  c", " a", ""});
  const auto tc = restricted("token", s);
  expect_valid(tc, {"a", " b   c ", "\tb c"});
}

TEST_CASE("simple_type_checker: pattern is anchored and applies after "
          "whitespace normalisation",
          "[validation][simple_type]") {
  facet_set f;
  f.patterns = {"[a-z]{3}"};
  const auto s = restricted("string", f);
  expect_valid(s, {"abc", "xyz"});
  expect_invalid(s, {"abcd", "ab", "ABC", "xabcx", "", " abc"});
  facet_set t;
  t.patterns = {"a b"};
  expect_valid(restricted("token", t), {"a b", " a   b ", "a\tb"});
  expect_invalid(restricted("string", t), {" a b", "a  b"});
  facet_set n;
  n.patterns = {"[0-9]+\\.[0-9]"};
  expect_valid(restricted("decimal", n), {"12.5", "0.0", " 3.1 "});
  expect_invalid(restricted("decimal", n), {"12", "12.55", ".5"});
}

TEST_CASE("simple_type_checker: the XSD name escapes work in patterns",
          "[validation][simple_type]") {
  facet_set f;
  f.patterns = {"\\i\\c*"};
  const auto c = restricted("string", f);
  expect_valid(c, {"a", "a-b.c1", "_x"});
  expect_invalid(c, {"1a", "", "a b"});
}

TEST_CASE("simple_type_checker: \\s is the XSD white space and nothing else",
          "[validation][simple_type]") {
  // XSD: \s is [#x20\t\n\r].  The engines also read the form feed (and the
  // vertical tab) as white space.
  std::vector<simple_type_options> engines(1);
#ifdef XB_HAS_RE2
  engines.emplace_back();
  engines.back().pattern_engine = xb::validation_engine::re2;
#endif
  for (const auto& options : engines) {
    const auto checker = [&](const std::string& pattern) {
      facet_set f;
      f.patterns = {pattern};
      return compile_in({restriction("r", xs("string"), f)}, "r", options);
    };
    for (const std::string pattern : {"\\s", "[\\s]", "[a\\s]"}) {
      INFO("pattern " << pattern);
      expect_valid(checker(pattern), {" ", "\t", "\n", "\r"});
      expect_invalid(checker(pattern), {"\f", "\v", "x1"});
    }
    for (const std::string pattern : {"\\S", "[\\S]"}) {
      INFO("pattern " << pattern);
      expect_valid(checker(pattern), {"\f", "\v", "x"});
      expect_invalid(checker(pattern), {" ", "\t", "\n", "\r"});
    }
    expect_invalid(checker("[^\\s]"), {" ", "\t", "\n", "\r"});
    expect_valid(checker("[^\\s]"), {"\f", "x"});
  }
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker examples: the RE2 engine agrees with std::regex "
          "on 7 common patterns and 13 texts",
          "[validation][simple_type][example]") {
  // These are examples.  The laws over the pattern trees (below) check the
  // agreement of the engines for generated patterns and texts.
  const std::vector<std::string> patterns = {
      "[a-z]{3}", "a|bc", "(ab)+c?", "\\d{2,3}", "\\i\\c*", "[^x]*", ".{2}"};
  const std::vector<std::string> texts = {"abc", "a",    "bc",  "ababc", "12",
                                          "123", "1234", "a-b", "xx",    "zz",
                                          "",    "ab",   "x"};
  simple_type_options re2_options;
  re2_options.pattern_engine = xb::validation_engine::re2;
  for (const auto& p : patterns) {
    facet_set f;
    f.patterns = {p};
    auto types = std::vector<simple_type>{restriction("r", xs("string"), f)};
    const auto std_c = compile_in(types, "r");
    const auto re2_c = compile_in(types, "r", re2_options);
    for (const auto& t : texts) {
      INFO("pattern " << p << " on [" << t << "]");
      CHECK(ok(std_c, t) == ok(re2_c, t));
    }
  }
}

TEST_CASE("simple_type_checker: the RE2 engine counts code points in a "
          "pattern",
          "[validation][simple_type]") {
  simple_type_options re2_options;
  re2_options.pattern_engine = xb::validation_engine::re2;
  facet_set f;
  f.patterns = {"."};
  const auto c =
      compile_in({restriction("r", xs("string"), f)}, "r", re2_options);
  CHECK(ok(c, "\xC3\xA9"));
  CHECK_FALSE(ok(c, "ab"));
}
#endif

TEST_CASE("simple_type_checker: bounds", "[validation][simple_type]") {
  facet_set f;
  f.min_inclusive = "5";
  f.max_inclusive = "10";
  expect_valid(restricted("int", f), {"5", "10", "7", "+7", "007"});
  expect_invalid(restricted("int", f), {"4", "11", "-5", "x", ""});
  facet_set e;
  e.min_exclusive = "5";
  e.max_exclusive = "10";
  expect_valid(restricted("int", e), {"6", "9"});
  expect_invalid(restricted("int", e), {"5", "10", "4", "11"});
  facet_set d;
  d.min_inclusive = "-1.5";
  d.max_exclusive = "1.50";
  expect_valid(restricted("decimal", d), {"-1.5", "-1.50", "0", "1.4999"});
  expect_invalid(restricted("decimal", d), {"-1.51", "1.5", "1.500"});
  facet_set dt;
  dt.min_inclusive = "2020-01-01";
  dt.max_inclusive = "2020-12-31";
  expect_valid(restricted("date", dt), {"2020-01-01", "2020-06-15"});
  expect_invalid(restricted("date", dt), {"2019-12-31", "2021-01-01"});
}

TEST_CASE("simple_type_checker: length facets count code points",
          "[validation][simple_type]") {
  facet_set two;
  two.length = 2;
  const auto c = restricted("string", two);
  expect_valid(c, {"ab",
                   "\xC3\xA9"
                   "a",
                   "\xE2\x82\xAC\xF0\x9F\x98\x80"});
  expect_invalid(c, {"", "a", "abc", "\xC3\xA9"});
  facet_set range;
  range.min_length = 1;
  range.max_length = 3;
  const auto r = restricted("token", range);
  expect_valid(r, {"a", "abc", " a b "});
  expect_invalid(r, {"", " ", "abcd"});
}

TEST_CASE("simple_type_checker: totalDigits and fractionDigits",
          "[validation][simple_type]") {
  facet_set f;
  f.total_digits = 5;
  f.fraction_digits = 2;
  const auto c = restricted("decimal", f);
  expect_valid(c, {"123.45", "1234.5", "0.10", "00123.4500", "0", "-99999",
                   "0.00", ".5", "12345.", "99999.00"});
  expect_invalid(c, {"1.234", "123456", "123.456", "1234.56", "0.001"});
  facet_set t;
  t.total_digits = 3;
  const auto i = restricted("integer", t);
  expect_valid(i, {"123", "-999", "0", "0007"});
  expect_invalid(i, {"1000", "-1234"});
}

// -- Examples: restriction chains

TEST_CASE("simple_type_checker: all steps of a chain must hold",
          "[validation][simple_type]") {
  facet_set a;
  a.max_inclusive = "100";
  facet_set b;
  b.min_inclusive = "10";
  b.max_inclusive = "200"; // wider than its base: the base still applies
  const auto c = compile_in(
      {restriction("a", xs("int"), a), restriction("b", mine("a"), b)}, "b");
  expect_valid(c, {"10", "100", "50"});
  expect_invalid(c, {"9", "101", "150", "x"});
}

TEST_CASE("simple_type_checker: a restriction keeps the whitespace rule of "
          "its base",
          "[validation][simple_type]") {
  const auto n =
      compile_in({restriction("r", xs("normalizedString"), {})}, "r");
  CHECK(n.normalize("a\tb  c") == "a b  c");
  const auto s = compile_in({restriction("r", xs("string"), {})}, "r");
  CHECK(s.normalize(" a\tb ") == " a\tb ");
  const auto t = compile_in(
      {restriction("r", xs("token"), {}), restriction("q", mine("r"), {})},
      "q");
  CHECK(t.normalize(" a \t b ") == "a b");
}

TEST_CASE(
    "simple_type_checker: the lexical rule of the base type still applies",
    "[validation][simple_type]") {
  facet_set f;
  f.max_length = 5;
  const auto c = restricted("NCName", f);
  expect_valid(c, {"abc", "a1234"});
  expect_invalid(c, {"a:b", "abcdef", "1a"});
}

// -- Examples: list and union

TEST_CASE("simple_type_checker: list types", "[validation][simple_type]") {
  const auto c = compile_in({list_of("l", xs("int"))}, "l");
  expect_valid(c, {"1 2 3", "", "  7  ", "1\n2\t3", "-5 +6"});
  expect_invalid(c, {"1 x", "1 2.5", "1 99999999999"});
  const auto reason = c.check("1 2 x");
  REQUIRE(reason.has_value());
  CHECK(reason->find('3') != std::string::npos); // names the item number
  CHECK(c.normalize("  1 \n 2 ") == "1 2");
  CHECK(c.same_value("1 2", "01  +2"));
  CHECK_FALSE(c.same_value("1 2", "1 2 3"));
  CHECK_FALSE(c.same_value("1 2", "2 1"));
}

TEST_CASE("simple_type_checker: length facets of a list count items",
          "[validation][simple_type]") {
  facet_set f;
  f.min_length = 2;
  f.max_length = 3;
  const auto c = compile_in({list_of("l", xs("string"), f)}, "l");
  expect_valid(c, {"a b", "a b c", "  a   b  "});
  expect_invalid(c, {"", "a", "a b c d"});
  facet_set exact;
  exact.length = 2;
  const auto e = compile_in(
      {list_of("l", xs("string")), restriction("e", mine("l"), exact)}, "e");
  expect_valid(e, {"x y"});
  expect_invalid(e, {"x", "x y z", ""});
}

TEST_CASE("simple_type_checker: a restriction of a list type",
          "[validation][simple_type]") {
  facet_set item_range;
  item_range.max_inclusive = "10";
  facet_set at_most_two;
  at_most_two.max_length = 2;
  facet_set listed;
  listed.enumeration = {"1 2", "5"};
  const auto c = compile_in({restriction("small", xs("int"), item_range),
                             list_of("l", mine("small")),
                             restriction("short_l", mine("l"), at_most_two)},
                            "short_l");
  expect_valid(c, {"", "1", "10 3"});
  expect_invalid(c, {"1 2 3", "11", "1 11"});
  const auto en = compile_in(
      {list_of("l", xs("int")), restriction("e", mine("l"), listed)}, "e");
  expect_valid(en, {"1 2", "01  2", "5", "+5"});
  expect_invalid(en, {"2 1", "1", "5 5", ""});
}

TEST_CASE("simple_type_checker: the built-in list types need one item",
          "[validation][simple_type]") {
  facet_set f;
  f.max_length = 2;
  const auto c = restricted("NMTOKENS", f);
  expect_valid(c, {"a", "a b"});
  expect_invalid(c, {"a b c", ""});
}

TEST_CASE("simple_type_checker: union types", "[validation][simple_type]") {
  const auto c = compile_in({union_of("u", {xs("int"), xs("boolean")})}, "u");
  expect_valid(c, {"5", "true", "0", " 5 ", "false"});
  expect_invalid(c, {"x", "5.5", "", "TRUE"});
  // The values come from different primitive types: they are not equal.
  CHECK_FALSE(c.same_value("1", "true"));
  CHECK(c.same_value("1", "01"));
  CHECK(c.same_value("true", "true"));
  CHECK_FALSE(builtin("boolean").same_value("true", "false"));
}

TEST_CASE("simple_type_checker: a union does not change the text, and each "
          "member applies its own whitespace rule",
          "[validation][simple_type]") {
  const auto c = compile_in({union_of("u", {xs("int"), xs("string")})}, "u");
  expect_valid(c, {" 5 ", " abc "});
  CHECK(c.normalize(" 5 ") == " 5 ");
  CHECK(c.same_value(" 5 ", "5"));
}

TEST_CASE("simple_type_checker: a union with nested varieties",
          "[validation][simple_type]") {
  facet_set big;
  big.min_inclusive = "1000";
  const auto c = compile_in({restriction("big", xs("int"), big),
                             list_of("ids", xs("NCName")),
                             union_of("u", {mine("big"), mine("ids")})},
                            "u");
  expect_valid(c, {"1000", "a b c", "5000", "x"});
  expect_invalid(c, {"999 5", "1 2", "-5"});
}

TEST_CASE("simple_type_checker: facets of a union restriction",
          "[validation][simple_type]") {
  facet_set f;
  f.enumeration = {"1", "true"};
  const auto c = compile_in({union_of("u", {xs("int"), xs("boolean")}),
                             restriction("e", mine("u"), f)},
                            "e");
  expect_valid(c, {"1", "01", "true"});
  expect_invalid(c, {"2", "false", "0"});
  facet_set p;
  p.patterns = {"[a-z0-9]+"};
  const auto q = compile_in({union_of("u", {xs("int"), xs("boolean")}),
                             restriction("e", mine("u"), p)},
                            "e");
  expect_valid(q, {"12", "true"});
  expect_invalid(q, {"-12", "TRUE"});
}

// -- Examples: copies

TEST_CASE("simple_type_checker: a copy keeps the behaviour",
          "[validation][simple_type]") {
  facet_set f;
  f.max_inclusive = "3";
  const auto a = restricted("int", f);
  const simple_type_checker b = a;
  simple_type_checker c = builtin("string");
  c = b;
  for (const char* t : {"1", "3", "4", "x"}) {
    CHECK(ok(a, t) == ok(b, t));
    CHECK(ok(a, t) == ok(c, t));
  }
}

// ============================================================================
// Properties
// ============================================================================

namespace {

  // -- Test-side decimal numbers

  // value = mantissa / 10^scale
  struct dec {
    long long mantissa = 0;
    int scale = 0;
  };

  long long
  pow10(int n) {
    long long r = 1;
    for (int i = 0; i < n; ++i)
      r *= 10;
    return r;
  }

  int
  compare_dec(const dec& a, const dec& b) {
    const int s = std::max(a.scale, b.scale);
    const long long x = a.mantissa * pow10(s - a.scale);
    const long long y = b.mantissa * pow10(s - b.scale);
    return x < y ? -1 : (x > y ? 1 : 0);
  }

  // Renders a decimal with a style: 0 plain, 1 with a plus sign, 2 with
  // leading zeros, 3 with trailing zeros, 4 with all of them.
  std::string
  render(const dec& d, int style) {
    const bool neg = d.mantissa < 0;
    std::string digits = std::to_string(neg ? -d.mantissa : d.mantissa);
    if (static_cast<int>(digits.size()) <= d.scale)
      digits.insert(0, static_cast<std::size_t>(d.scale) + 1 - digits.size(),
                    '0');
    std::string integer = digits.substr(0, digits.size() - d.scale);
    std::string fraction = digits.substr(digits.size() - d.scale);
    if (style == 2 || style == 4) integer.insert(0, "00");
    if (style == 3 || style == 4) fraction += "00";
    std::string out;
    if (neg)
      out += '-';
    else if (style == 1 || style == 4)
      out += '+';
    out += integer;
    if (!fraction.empty()) out += "." + fraction;
    return out;
  }

  rc::Gen<dec>
  gen_dec() {
    return rc::gen::map(
        rc::gen::pair(rc::gen::inRange<long long>(-2000, 2001),
                      rc::gen::inRange(0, 4)),
        [](std::pair<long long, int> p) { return dec{p.first, p.second}; });
  }

  rc::Gen<int>
  gen_style() {
    return rc::gen::inRange(0, 5);
  }

  // A decimal that is often equal to, or next to, one of the given ones.
  rc::Gen<dec>
  gen_dec_near(std::vector<dec> anchors) {
    if (anchors.empty()) return gen_dec();
    return rc::gen::oneOf(
        gen_dec(), gen_dec(),
        rc::gen::map(
            rc::gen::pair(rc::gen::elementOf(anchors), rc::gen::inRange(-1, 2)),
            [](std::pair<dec, int> p) {
              return dec{p.first.mantissa + p.second, p.first.scale};
            }));
  }

  // -- Integer ranges
  //
  // An integer is a sign and a string of decimal digits.  The reference
  // compares the strings, so it has no limit on the size of a number.

  struct big {
    bool negative = false;
    std::string digits = "0"; // no leading zero, except for the zero itself
  };

  big
  make_big(bool negative, std::string digits) {
    const auto first = digits.find_first_not_of('0');
    digits = first == std::string::npos ? "0" : digits.substr(first);
    return big{negative && digits != "0", std::move(digits)};
  }

  // Negative when a < b in magnitude, zero when equal, else positive.
  int
  compare_magnitude(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
    return a.compare(b);
  }

  bool
  less(const big& a, const big& b) {
    if (a.negative != b.negative) return a.negative;
    return a.negative ? compare_magnitude(b.digits, a.digits) < 0
                      : compare_magnitude(a.digits, b.digits) < 0;
  }

  std::string
  add_one(std::string digits) {
    std::size_t i = digits.size();
    while (i > 0 && digits[i - 1] == '9')
      digits[--i] = '0';
    if (i == 0)
      digits.insert(0, "1");
    else
      ++digits[i - 1];
    return digits;
  }

  // Requires digits != "0".
  std::string
  subtract_one(std::string digits) {
    std::size_t i = digits.size();
    while (digits[i - 1] == '0')
      digits[--i] = '9';
    --digits[i - 1];
    return make_big(false, digits).digits;
  }

  // The integer one above (delta 1) or one below (delta -1).
  big
  step(const big& v, int delta) {
    const bool up = delta > 0;
    const bool is_zero = v.digits == "0";
    if (up != v.negative || is_zero) {
      // The magnitude grows, or the zero leaves zero.
      if (is_zero && !up) return big{true, "1"};
      return make_big(v.negative, add_one(v.digits));
    }
    return make_big(v.negative, subtract_one(v.digits));
  }

  struct int_range {
    std::string name;
    std::optional<big> lo;
    std::optional<big> hi;
  };

  const std::vector<int_range>&
  int_ranges() {
    static const std::vector<int_range> table = {
        {"integer", std::nullopt, std::nullopt},
        {"nonPositiveInteger", std::nullopt, make_big(false, "0")},
        {"negativeInteger", std::nullopt, make_big(true, "1")},
        {"nonNegativeInteger", make_big(false, "0"), std::nullopt},
        {"positiveInteger", make_big(false, "1"), std::nullopt},
        {"long", make_big(true, "9223372036854775808"),
         make_big(false, "9223372036854775807")},
        {"int", make_big(true, "2147483648"), make_big(false, "2147483647")},
        {"short", make_big(true, "32768"), make_big(false, "32767")},
        {"byte", make_big(true, "128"), make_big(false, "127")},
        {"unsignedLong", make_big(false, "0"),
         make_big(false, "18446744073709551615")},
        {"unsignedInt", make_big(false, "0"), make_big(false, "4294967295")},
        {"unsignedShort", make_big(false, "0"), make_big(false, "65535")},
        {"unsignedByte", make_big(false, "0"), make_big(false, "255")}};
    return table;
  }

  bool
  in_range(const int_range& r, const big& v) {
    return (!r.lo || !less(v, *r.lo)) && (!r.hi || !less(*r.hi, v));
  }

  std::string
  to_text(const big& v) {
    return (v.negative ? "-" : "") + v.digits;
  }

  // Values near the edges of the range, or anywhere up to 40 digits.  The
  // edges include the limits of 64 bits and the numbers next to them.
  rc::Gen<big>
  gen_big_near(const int_range& r) {
    std::vector<big> edges = {make_big(false, "0"),
                              make_big(false, "1"),
                              make_big(true, "1"),
                              make_big(false, "18446744073709551615"),
                              make_big(false, "18446744073709551616"),
                              make_big(true, "9223372036854775808"),
                              make_big(true, "9223372036854775809")};
    if (r.lo) edges.push_back(*r.lo);
    if (r.hi) edges.push_back(*r.hi);
    auto near_edge = rc::gen::map(
        rc::gen::pair(rc::gen::elementOf(edges), rc::gen::inRange(-1, 2)),
        [](std::pair<big, int> p) {
          return p.second == 0 ? p.first : step(p.first, p.second);
        });
    auto anywhere = rc::gen::map(
        rc::gen::pair(rc::gen::arbitrary<bool>(),
                      rc::gen::container<std::string>(
                          rc::gen::elementOf(std::string("0123456789")))),
        [](std::pair<bool, std::string> p) {
          if (p.second.size() > 40) p.second.resize(40);
          return make_big(p.first, p.second);
        });
    auto small =
        rc::gen::map(rc::gen::pair(rc::gen::arbitrary<bool>(),
                                   rc::gen::inRange<unsigned>(0, 300)),
                     [](std::pair<bool, unsigned> p) {
                       return make_big(p.first, std::to_string(p.second));
                     });
    return rc::gen::oneOf(near_edge, near_edge, anywhere, small);
  }

  // -- Strings

  // Units of different UTF-8 lengths.
  const std::array<std::string, 6> units = {
      "a", "Z", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "7"};

  struct text_of_units {
    std::size_t count = 0;
    std::string text;
  };

  rc::Gen<text_of_units>
  gen_units(std::size_t most) {
    return rc::gen::map(rc::gen::container<std::vector<std::size_t>>(
                            rc::gen::inRange<std::size_t>(0, units.size())),
                        [most](std::vector<std::size_t> picks) {
                          if (picks.size() > most) picks.resize(most);
                          text_of_units t;
                          t.count = picks.size();
                          for (auto p : picks)
                            t.text += units[p];
                          return t;
                        });
  }

  // Whitespace noise: a run of the four XML whitespace characters.
  rc::Gen<std::string>
  gen_space(std::size_t most = 3) {
    return rc::gen::map(rc::gen::container<std::string>(
                            rc::gen::elementOf(std::string(" \t\r\n"))),
                        [most](std::string s) {
                          if (s.size() > most) s.resize(most);
                          return s;
                        });
  }

  // -- Binary values

  std::string
  hex_of(const std::string& bytes, bool upper) {
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    std::string out;
    for (unsigned char b : bytes) {
      out += digits[b >> 4];
      out += digits[b & 15];
    }
    return out;
  }

  std::string
  base64_of(const std::string& bytes) {
    static const char* alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
      const unsigned b0 = static_cast<unsigned char>(bytes[i]);
      const unsigned b1 =
          i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) : 0;
      const unsigned b2 =
          i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0;
      const unsigned triple = (b0 << 16) | (b1 << 8) | b2;
      out += alphabet[(triple >> 18) & 63];
      out += alphabet[(triple >> 12) & 63];
      out += i + 1 < bytes.size() ? alphabet[(triple >> 6) & 63] : '=';
      out += i + 2 < bytes.size() ? alphabet[triple & 63] : '=';
    }
    return out;
  }

  rc::Gen<std::string>
  gen_bytes() {
    return rc::gen::mapcat(
        rc::gen::inRange<std::size_t>(0, 10), [](std::size_t n) {
          return rc::gen::container<std::string>(n, rc::gen::arbitrary<char>());
        });
  }

  // -- A corpus of texts for the laws that go over many types

  const std::vector<std::string>&
  corpus() {
    static const std::vector<std::string> texts = {"",
                                                   " ",
                                                   "a",
                                                   "abc",
                                                   "a b",
                                                   "1",
                                                   "0",
                                                   "-1",
                                                   "+5",
                                                   "1.5",
                                                   ".5",
                                                   "5.",
                                                   "1e3",
                                                   "INF",
                                                   "-INF",
                                                   "NaN",
                                                   "true",
                                                   "false",
                                                   "TRUE",
                                                   "0aFF",
                                                   "0g",
                                                   "QUJD",
                                                   "QQ==",
                                                   "QQ=",
                                                   "P1D",
                                                   "PT1H",
                                                   "P1Y2M",
                                                   "-P1D",
                                                   "P",
                                                   "2020-01-02",
                                                   "2020-01-02Z",
                                                   "2020-13-01",
                                                   "2020-01-02T03:04:05",
                                                   "2020-01-02T03:04:05Z",
                                                   "03:04:05",
                                                   "24:00:00",
                                                   "2020",
                                                   "--05",
                                                   "---17",
                                                   "--05-17",
                                                   "2020-05",
                                                   "a:b",
                                                   "p:q",
                                                   "1a",
                                                   "en-US",
                                                   "http://x/y",
                                                   "%zz",
                                                   "\xC3\xA9",
                                                   "a  b",
                                                   "x y z",
                                                   "255",
                                                   "256",
                                                   "-129",
                                                   "32767",
                                                   "12345678901234567890"};
    return texts;
  }

  rc::Gen<std::string>
  gen_corpus_text() {
    return rc::gen::map(
        rc::gen::tuple(rc::gen::elementOf(corpus()), gen_space(), gen_space(),
                       rc::gen::inRange(0, 4)),
        [](std::tuple<std::string, std::string, std::string, int> t) {
          // Mostly the text as it is, sometimes with whitespace around it.
          const auto& [text, before, after, mode] = t;
          return mode == 0 ? before + text + after : text;
        });
  }

  // The types that the laws over many types go through.
  const std::vector<simple_type_checker>&
  type_pool() {
    static const std::vector<simple_type_checker> pool = [] {
      std::vector<simple_type_checker> out;
      for (const auto& n : builtin_names)
        out.push_back(builtin(n));
      facet_set f;
      f.min_inclusive = "-5";
      f.max_exclusive = "200";
      f.enumeration = {"1", "2", "255", "-3"};
      auto set =
          schema_of({restriction("r1", xs("int"), f),
                     list_of("l1", xs("short")), list_of("l2", xs("token")),
                     union_of("u1", {xs("int"), xs("boolean"), xs("date")}),
                     union_of("u2", {xs("token"), xs("hexBinary")}),
                     restriction("r2", xs("normalizedString"), {})});
      for (const char* n : {"r1", "l1", "l2", "u1", "u2", "r2"})
        out.push_back(compile_simple_type(set, mine(n)));
      return out;
    }();
    return pool;
  }

  std::string
  mutate(std::string text, int how, std::size_t where) {
    if (text.empty()) return text;
    where %= text.size();
    switch (how) {
      case 0:
        text.erase(where, 1);
        break;
      case 1:
        text.insert(where, "x");
        break;
      case 2:
        text[where] = '-';
        break;
      default:
        break;
    }
    return text;
  }

  rc::Gen<std::string>
  gen_pool_text() {
    return rc::gen::map(
        rc::gen::tuple(gen_corpus_text(), rc::gen::inRange(0, 6),
                       rc::gen::arbitrary<std::size_t>()),
        [](std::tuple<std::string, int, std::size_t> t) {
          return mutate(std::get<0>(t), std::get<1>(t), std::get<2>(t));
        });
  }

} // namespace

// -- Laws: whitespace

TEST_CASE("simple_type_checker law: normalize is idempotent and check "
          "ignores what the whitespace rule removes",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto& c = *rc::gen::elementOf(type_pool());
    const auto text = *gen_pool_text();
    RC_LOG() << "text [" << text << "]\n";
    const auto once = c.normalize(text);
    RC_ASSERT(c.normalize(once) == once);
    RC_ASSERT(c.check(text).has_value() == c.check(once).has_value());
    RC_CLASSIFY(!c.check(text).has_value(), "valid");
    RC_CLASSIFY(once != text, "changed by the whitespace rule");
  }));
}

TEST_CASE("simple_type_checker law: same_value is reflexive on valid values "
          "and symmetric",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto& c = *rc::gen::elementOf(type_pool());
    const auto a = *gen_pool_text();
    const auto b = *gen_pool_text();
    RC_LOG() << "a [" << a << "] b [" << b << "]\n";
    const bool valid = ok(c, a);
    RC_CLASSIFY(valid, "valid");
    RC_ASSERT(c.same_value(a, a) == valid);
    RC_ASSERT(c.same_value(a, b) == c.same_value(b, a));
    if (c.same_value(a, b)) { RC_ASSERT(ok(c, a) && ok(c, b)); }
  }));
}

// -- Laws: the integer types

TEST_CASE("simple_type_checker law: a bounded integer type accepts exactly "
          "the numbers in its range",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto& range = *rc::gen::elementOf(int_ranges());
    const auto v = *gen_big_near(range);
    const auto text = to_text(v);
    const auto padded = *gen_space() + text + *gen_space();
    RC_LOG() << range.name << " [" << padded << "]\n";
    const bool expected = in_range(range, v);
    RC_CLASSIFY(expected, "in range");
    RC_ASSERT(ok(builtin(range.name), padded) == expected);
    RC_ASSERT(ok(builtin("decimal"), padded));
  }));
}

TEST_CASE("simple_type_checker law: integer types reject a fraction",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto& range = *rc::gen::elementOf(int_ranges());
    const auto v = *gen_big_near(range);
    const auto text = to_text(v) + *rc::gen::element<std::string>(".0", ".5");
    RC_LOG() << range.name << " [" << text << "]\n";
    RC_ASSERT(!ok(builtin(range.name), text));
  }));
}

// -- Laws: decimal

TEST_CASE("simple_type_checker law: decimal bounds agree with the reference "
          "order",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto lo = *gen_dec();
    const auto hi = *gen_dec();
    const bool use_lo_in = *rc::gen::arbitrary<bool>();
    const bool use_hi_in = *rc::gen::arbitrary<bool>();
    const bool use_lo_ex = *rc::gen::arbitrary<bool>();
    const bool use_hi_ex = *rc::gen::arbitrary<bool>();
    const auto x = *gen_dec_near({lo, hi});
    facet_set f;
    if (use_lo_in) f.min_inclusive = render(lo, *gen_style());
    if (use_hi_in) f.max_inclusive = render(hi, *gen_style());
    if (use_lo_ex) f.min_exclusive = render(lo, *gen_style());
    if (use_hi_ex) f.max_exclusive = render(hi, *gen_style());
    const auto text = render(x, *gen_style());
    RC_LOG() << "x " << text << " min_in " << f.min_inclusive.value_or("-")
             << " max_in " << f.max_inclusive.value_or("-") << " min_ex "
             << f.min_exclusive.value_or("-") << " max_ex "
             << f.max_exclusive.value_or("-") << "\n";
    const bool expected = (!use_lo_in || compare_dec(x, lo) >= 0) &&
                          (!use_hi_in || compare_dec(x, hi) <= 0) &&
                          (!use_lo_ex || compare_dec(x, lo) > 0) &&
                          (!use_hi_ex || compare_dec(x, hi) < 0);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("decimal", f), text) == expected);
  }));
}

TEST_CASE("simple_type_checker law: decimal same_value is numeric equality",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_dec();
    const auto b = *rc::gen::oneOf(
        rc::gen::just(a),
        rc::gen::map(
            rc::gen::inRange(0, 3),
            [a](int up) { return dec{a.mantissa * pow10(up), a.scale + up}; }),
        gen_dec());
    const auto ta = render(a, *gen_style());
    const auto tb = render(b, *gen_style());
    RC_LOG() << ta << " " << tb << "\n";
    const bool expected = compare_dec(a, b) == 0;
    RC_CLASSIFY(expected, "equal");
    RC_ASSERT(builtin("decimal").same_value(ta, tb) == expected);
  }));
}

TEST_CASE("simple_type_checker law: enumeration accepts exactly the listed "
          "values",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto members = *rc::gen::container<std::vector<dec>>(gen_dec());
    if (members.empty()) return;
    facet_set f;
    for (const auto& m : members)
      f.enumeration.push_back(render(m, *gen_style()));
    const auto x = *gen_dec_near(members);
    const auto text = render(x, *gen_style());
    RC_LOG() << "x " << text << " in " << f.enumeration.size() << " values\n";
    bool expected = false;
    for (const auto& m : members)
      expected = expected || compare_dec(x, m) == 0;
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("decimal", f), text) == expected);
  }));
}

TEST_CASE("simple_type_checker law: digits facets count significant digits",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto total = *rc::gen::inRange<std::size_t>(1, 6);
    const auto fraction = *rc::gen::inRange<std::size_t>(0, 4);
    const auto x = *gen_dec();
    facet_set f;
    f.total_digits = total;
    f.fraction_digits = fraction;
    // The reference: the digits of the number without zeros at both ends.
    long long m = x.mantissa < 0 ? -x.mantissa : x.mantissa;
    int scale = x.scale;
    while (scale > 0 && m % 10 == 0) {
      m /= 10;
      --scale;
    }
    const std::size_t digits = std::to_string(m).size();
    const std::size_t integer_digits =
        m == 0
            ? 0
            : (digits > static_cast<std::size_t>(scale) ? digits - scale : 0);
    const std::size_t all = std::max<std::size_t>(1, integer_digits + scale);
    const bool expected =
        all <= total && static_cast<std::size_t>(scale) <= fraction;
    const auto text = render(x, *gen_style());
    RC_LOG() << text << " total " << total << " fraction " << fraction << "\n";
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("decimal", f), text) == expected);
  }));
}

// -- Laws: chains

TEST_CASE("simple_type_checker law: a restriction never accepts what its base "
          "rejects",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto a_ends =
        *rc::gen::pair(rc::gen::inRange(-50, 50), rc::gen::inRange(-50, 50));
    const auto b_ends =
        *rc::gen::pair(rc::gen::inRange(-50, 50), rc::gen::inRange(-50, 50));
    const int a_lo = std::min(a_ends.first, a_ends.second);
    const int a_hi = std::max(a_ends.first, a_ends.second);
    const int b_lo = std::min(b_ends.first, b_ends.second);
    const int b_hi = std::max(b_ends.first, b_ends.second);
    const bool b_wide = *rc::gen::arbitrary<bool>();
    const auto x = *rc::gen::inRange(-60, 60);
    facet_set a;
    a.min_inclusive = std::to_string(a_lo);
    a.max_inclusive = std::to_string(a_hi);
    facet_set b;
    b.min_inclusive = std::to_string(b_lo);
    b.max_inclusive = std::to_string(b_hi);
    if (b_wide) b.max_inclusive = std::to_string(b_hi + 100);
    const auto types = std::vector<simple_type>{
        restriction("a", xs("integer"), a), restriction("b", mine("a"), b)};
    const auto parent = compile_in(types, "a");
    const auto child = compile_in(types, "b");
    const auto text = std::to_string(x);
    RC_LOG() << "x " << text << " a [" << a_lo << ", " << a_hi << "] b ["
             << b_lo << ", " << (b_wide ? b_hi + 100 : b_hi) << "]\n";
    const bool in_a = x >= a_lo && x <= a_hi;
    const bool in_b = x >= b_lo && x <= (b_wide ? b_hi + 100 : b_hi);
    RC_CLASSIFY(in_a && in_b, "accepted by both");
    RC_CLASSIFY(in_a && !in_b, "accepted by the base only");
    RC_ASSERT(ok(parent, text) == in_a);
    RC_ASSERT(ok(child, text) == (in_a && in_b));
    if (ok(child, text)) { RC_ASSERT(ok(parent, text)); }
  }));
}

// -- Laws: string lengths

TEST_CASE("simple_type_checker law: string length facets count code points",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto t = *gen_units(6);
    const auto min = *rc::gen::inRange<std::size_t>(0, 4);
    const auto max = *rc::gen::inRange<std::size_t>(2, 8);
    const auto exact = *rc::gen::inRange<std::size_t>(0, 7);
    const bool use_exact = *rc::gen::inRange(0, 4) == 0;
    facet_set f;
    f.min_length = min;
    f.max_length = max;
    if (use_exact) f.length = exact;
    RC_LOG() << "[" << t.text << "] units " << t.count << " min " << min
             << " max " << max << (use_exact ? " exact " : " no exact ")
             << exact << "\n";
    const bool expected =
        t.count >= min && t.count <= max && (!use_exact || t.count == exact);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("string", f), t.text) == expected);
  }));
}

TEST_CASE("simple_type_checker example: a fixed pattern matches the whole text",
          "[validation][simple_type][example]") {
  // This is an example, not a law: the tree-based laws below (the patterns
  // that the generator builds from a tree) include it.  The pattern
  // [a-c]+[0-9]? in the reference: letters, then at most one digit.
  CHECK(rc::check([] {
    const auto letters_part = *rc::gen::map(
        rc::gen::container<std::string>(rc::gen::elementOf(std::string("abc"))),
        [](std::string t) {
          if (t.size() > 4) t.resize(4);
          return t;
        });
    const auto tail =
        *rc::gen::element<std::string>("", "", "0", "7", "77", "d", "a", "7a");
    const auto text = letters_part + tail;
    std::size_t i = 0;
    while (i < text.size() && text[i] >= 'a' && text[i] <= 'c')
      ++i;
    const std::size_t letters = i;
    if (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
    const bool expected = letters >= 1 && i == text.size();
    facet_set f;
    f.patterns = {"[a-c]+[0-9]?"};
    RC_LOG() << "[" << text << "]\n";
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("string", f), text) == expected);
  }));
}

// -- Laws: binary types

TEST_CASE("simple_type_checker law: binary types accept the encoding of any "
          "octets and count them",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto bytes = *gen_bytes();
    const bool upper = *rc::gen::arbitrary<bool>();
    const auto hex = hex_of(bytes, upper);
    const auto b64 = base64_of(bytes);
    const auto limit = *rc::gen::inRange<std::size_t>(0, 10);
    facet_set f;
    f.max_length = limit;
    RC_LOG() << "hex [" << hex << "] base64 [" << b64 << "] limit " << limit
             << "\n";
    const bool within = bytes.size() <= limit;
    RC_CLASSIFY(within, "within the limit");
    RC_ASSERT(ok(builtin("hexBinary"), hex));
    RC_ASSERT(ok(builtin("base64Binary"), b64));
    RC_ASSERT(ok(restricted("hexBinary", f), hex) == within);
    RC_ASSERT(ok(restricted("base64Binary", f), b64) == within);
    RC_ASSERT(builtin("hexBinary")
                  .same_value(hex_of(bytes, true), hex_of(bytes, false)));
    // One more digit makes the length odd.
    RC_ASSERT(!ok(builtin("hexBinary"), hex + "0"));
    // A changed length makes the padding wrong.
    RC_ASSERT(!ok(builtin("base64Binary"), b64 + "A"));
  }));
}

// -- Laws: float lexical forms

TEST_CASE("simple_type_checker law: float lexical forms follow the grammar",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto sign = *rc::gen::element<std::string>("", "+", "-");
    const auto digits_gen =
        rc::gen::mapcat(rc::gen::inRange<std::size_t>(0, 4), [](std::size_t n) {
          return rc::gen::container<std::string>(
              n, rc::gen::elementOf(std::string("0123456789")));
        });
    const auto whole = *digits_gen;
    const bool dot = *rc::gen::arbitrary<bool>();
    const auto frac = *digits_gen;
    const bool has_exp = *rc::gen::arbitrary<bool>();
    const auto exp_sign = *rc::gen::element<std::string>("", "+", "-");
    const auto exp_digits = *digits_gen;
    const auto exp_letter = *rc::gen::element<std::string>("e", "E");
    std::string text = sign + whole + (dot ? "." + frac : "");
    if (has_exp) text += exp_letter + exp_sign + exp_digits;
    const bool mantissa_ok = !whole.empty() || (dot && !frac.empty());
    const bool expected = mantissa_ok && (!has_exp || !exp_digits.empty());
    RC_LOG() << "[" << text << "]\n";
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(builtin("float"), text) == expected);
    RC_ASSERT(ok(builtin("double"), text) == expected);
  }));
}

// -- Laws: dates and durations

namespace {

  struct ymd {
    int year = 2000;
    unsigned month = 1;
    unsigned day = 1;
  };

  std::string
  two(unsigned v) {
    return (v < 10 ? "0" : "") + std::to_string(v);
  }

  // The text of a year: a sign for a negative year, and four digits at least.
  std::string
  year_text(int year) {
    std::string digits = std::to_string(year < 0 ? -year : year);
    digits.insert(0, 4 - std::min<std::size_t>(4, digits.size()), '0');
    return (year < 0 ? "-" : "") + digits;
  }

  std::string
  date_text(const ymd& d) {
    return year_text(d.year) + "-" + two(d.month) + "-" + two(d.day);
  }

  // Years around the dates of the older tests, across the whole range, and
  // at the edges of the rules of the leap year.
  rc::Gen<int>
  gen_year() {
    return rc::gen::oneOf(
        rc::gen::inRange(1998, 2004), rc::gen::inRange(-9999, 10000),
        rc::gen::element(1600, 1700, 1900, 2000, 2100, 2400, 0, -1, -4, -100,
                         -400, 4, 100, 400, 9999, -9999));
  }

  rc::Gen<ymd>
  gen_ymd() {
    return rc::gen::map(
        rc::gen::tuple(gen_year(), rc::gen::inRange(1u, 13u),
                       rc::gen::inRange(1u, 32u)),
        [](std::tuple<int, unsigned, unsigned> t) {
          const auto [y, m, d] = t;
          // Clamp the day to a day of that month.
          const std::chrono::year_month_day_last last{
              std::chrono::year{y} / std::chrono::month{m} / std::chrono::last};
          const unsigned most = static_cast<unsigned>(last.day());
          return ymd{y, m, std::min(d, most)};
        });
  }

  std::chrono::sys_seconds
  utc_of(const ymd& d, int hour, int minute, int second, int offset_minutes) {
    using namespace std::chrono;
    const sys_days day{year{d.year} / month{d.month} /
                       ::std::chrono::day{d.day}};
    return time_point_cast<seconds>(day) + hours{hour} + minutes{minute} +
           seconds{second} - minutes{offset_minutes};
  }

  // The text of a zone.  A zone of zero has three forms: style 0 gives Z,
  // style 1 gives +00:00 and style 2 gives -00:00.
  std::string
  zone_text(int offset_minutes, int style = 0) {
    if (offset_minutes == 0) {
      return style == 0 ? "Z" : (style == 1 ? "+00:00" : "-00:00");
    }
    const int a = offset_minutes < 0 ? -offset_minutes : offset_minutes;
    return std::string(offset_minutes < 0 ? "-" : "+") + two(a / 60) + ":" +
           two(a % 60);
  }

  // A zone offset in minutes: whole hours, or any minute, with the limits.
  rc::Gen<int>
  gen_zone() {
    return rc::gen::oneOf(
        rc::gen::map(rc::gen::inRange(-14, 15), [](int h) { return h * 60; }),
        rc::gen::inRange(-840, 841), rc::gen::element(-840, 840, 0, 330, -570));
  }

} // namespace

TEST_CASE("simple_type_checker law: date bounds follow the calendar order",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto lo = *gen_ymd();
    const auto hi = *gen_ymd();
    const auto x =
        *rc::gen::oneOf(gen_ymd(), rc::gen::just(lo), rc::gen::just(hi));
    const bool lo_exclusive = *rc::gen::arbitrary<bool>();
    const bool hi_exclusive = *rc::gen::arbitrary<bool>();
    facet_set f;
    (lo_exclusive ? f.min_exclusive : f.min_inclusive) = date_text(lo);
    (hi_exclusive ? f.max_exclusive : f.max_inclusive) = date_text(hi);
    const auto key = [](const ymd& d) {
      return std::make_tuple(d.year, d.month, d.day);
    };
    const bool above = lo_exclusive ? key(x) > key(lo) : key(x) >= key(lo);
    const bool below = hi_exclusive ? key(x) < key(hi) : key(x) <= key(hi);
    RC_LOG() << date_text(x) << " in " << date_text(lo) << " .. "
             << date_text(hi) << "\n";
    RC_CLASSIFY(above && below, "member");
    RC_ASSERT(ok(restricted("date", f), date_text(x)) == (above && below));
  }));
}

TEST_CASE("simple_type_checker law: dateTime values with a zone compare as "
          "instants",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto d1 = *gen_ymd();
    const auto d2 = *gen_ymd();
    const auto h1 = *rc::gen::inRange(0, 24);
    const auto h2 = *rc::gen::inRange(0, 24);
    const auto m1 = *rc::gen::inRange(0, 60);
    const auto m2 = *rc::gen::inRange(0, 60);
    const auto s1 = *rc::gen::inRange(0, 60);
    const auto s2 = *rc::gen::inRange(0, 60);
    const auto z1 = *gen_zone();
    const auto z2 = *gen_zone();
    const auto zone_style1 = *rc::gen::inRange(0, 3);
    const auto zone_style2 = *rc::gen::inRange(0, 3);
    const auto text1 = date_text(d1) + "T" + two(static_cast<unsigned>(h1)) +
                       ":" + two(static_cast<unsigned>(m1)) + ":" +
                       two(static_cast<unsigned>(s1)) +
                       zone_text(z1, zone_style1);
    const auto text2 = date_text(d2) + "T" + two(static_cast<unsigned>(h2)) +
                       ":" + two(static_cast<unsigned>(m2)) + ":" +
                       two(static_cast<unsigned>(s2)) +
                       zone_text(z2, zone_style2);
    const auto i1 = utc_of(d1, h1, m1, s1, z1);
    const auto i2 = utc_of(d2, h2, m2, s2, z2);
    facet_set f;
    f.min_inclusive = text1;
    RC_LOG() << text2 << " >= " << text1 << "\n";
    RC_CLASSIFY(i2 >= i1, "member");
    RC_CLASSIFY(i2 == i1, "same instant");
    RC_ASSERT(ok(restricted("dateTime", f), text2) == (i2 >= i1));
    RC_ASSERT(builtin("dateTime").same_value(text1, text2) == (i1 == i2));
  }));
}

TEST_CASE("simple_type_checker law: dayTimeDuration bounds follow the total "
          "seconds",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto gen_parts =
        rc::gen::tuple(rc::gen::inRange(0, 3), rc::gen::inRange(0, 30),
                       rc::gen::inRange(0, 70), rc::gen::inRange(0, 70));
    const auto a = *gen_parts;
    const auto b = *gen_parts;
    const auto seconds_of = [](const std::tuple<int, int, int, int>& p) {
      const auto [d, h, m, s] = p;
      return ((d * 24L + h) * 60L + m) * 60L + s;
    };
    const auto text_of = [](const std::tuple<int, int, int, int>& p) {
      const auto [d, h, m, s] = p;
      return "P" + std::to_string(d) + "DT" + std::to_string(h) + "H" +
             std::to_string(m) + "M" + std::to_string(s) + "S";
    };
    facet_set f;
    f.max_exclusive = text_of(a);
    RC_LOG() << text_of(b) << " < " << text_of(a) << "\n";
    const bool expected = seconds_of(b) < seconds_of(a);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("dayTimeDuration", f), text_of(b)) == expected);
    RC_ASSERT(builtin("dayTimeDuration").same_value(text_of(a), text_of(b)) ==
              (seconds_of(a) == seconds_of(b)));
  }));
}

TEST_CASE("simple_type_checker law: yearMonthDuration bounds follow the total "
          "months",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto ay = *rc::gen::inRange(0, 4);
    const auto am = *rc::gen::inRange(0, 30);
    const auto by = *rc::gen::inRange(0, 4);
    const auto bm = *rc::gen::inRange(0, 30);
    const auto neg = *rc::gen::arbitrary<bool>();
    const auto text = [](int y, int m, bool negative) {
      return std::string(negative ? "-" : "") + "P" + std::to_string(y) + "Y" +
             std::to_string(m) + "M";
    };
    const int a = ay * 12 + am;
    const int b = (neg ? -1 : 1) * (by * 12 + bm);
    facet_set f;
    f.min_inclusive = text(ay, am, false);
    RC_LOG() << text(by, bm, neg) << " >= " << text(ay, am, false) << "\n";
    const bool expected = b >= a;
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(ok(restricted("yearMonthDuration", f), text(by, bm, neg)) ==
              expected);
  }));
}

// -- Laws: list and union

TEST_CASE("simple_type_checker law: a list accepts the join of its items "
          "exactly when each item is valid and the count fits",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto item_gen = rc::gen::weightedOneOf<std::string>(
        {{8, rc::gen::map(rc::gen::inRange(-32768, 32768),
                          [](int v) { return std::to_string(v); })},
         {1, rc::gen::element<std::string>("32767", "-32768")},
         {1, rc::gen::element<std::string>("x", "1.5", "32768", "-32769")}});
    const auto count = *rc::gen::inRange<std::size_t>(0, 7);
    const auto items =
        *rc::gen::container<std::vector<std::string>>(count, item_gen);
    const auto min = *rc::gen::inRange<std::size_t>(0, 3);
    const auto max = *rc::gen::inRange<std::size_t>(1, 6);
    facet_set f;
    f.min_length = min;
    f.max_length = max;
    std::string text = *gen_space(2);
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (i > 0)
        text += *rc::gen::map(gen_space(), [](std::string s) {
          return s.empty() ? std::string(" ") : s;
        });
      text += items[i];
    }
    text += *gen_space(2);
    bool items_valid = true;
    for (const auto& item : items)
      items_valid = items_valid && ok(builtin("short"), item);
    const bool expected =
        items_valid && items.size() >= min && items.size() <= max;
    RC_LOG() << "[" << text << "] items " << items.size() << " min " << min
             << " max " << max << "\n";
    RC_CLASSIFY(expected, "member");
    RC_CLASSIFY(items_valid, "all items valid");
    const auto c = compile_in({list_of("l", xs("short"), f)}, "l");
    RC_ASSERT(ok(c, text) == expected);
  }));
}

TEST_CASE("simple_type_checker law: a union accepts exactly when some member "
          "accepts",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    static const std::vector<std::string> candidates = {
        "int",   "boolean",  "date",    "hexBinary",
        "gYear", "duration", "decimal", "NCName"};
    const auto members =
        *rc::gen::map(rc::gen::container<std::vector<std::size_t>>(
                          rc::gen::inRange<std::size_t>(0, candidates.size())),
                      [](std::vector<std::size_t> picks) {
                        if (picks.empty()) picks.push_back(0);
                        if (picks.size() > 4) picks.resize(4);
                        return picks;
                      });
    const auto text = *gen_pool_text();
    std::vector<qname> names;
    bool any = false;
    for (auto p : members) {
      names.push_back(xs(candidates[p]));
      any = any || ok(builtin(candidates[p]), text);
    }
    RC_LOG() << "[" << text << "] members " << members.size() << "\n";
    RC_CLASSIFY(any, "member");
    const auto u = compile_in({union_of("u", names)}, "u");
    RC_ASSERT(ok(u, text) == any);
  }));
}

// -- Laws: the built-in types over arbitrary text

TEST_CASE("simple_type_checker law: check never throws and gives a reason "
          "exactly when the text is rejected",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto& c = *rc::gen::elementOf(type_pool());
    const auto text =
        *rc::gen::container<std::string>(rc::gen::arbitrary<char>());
    const auto reason = c.check(text);
    if (reason) { RC_ASSERT(!reason->empty()); }
    RC_CLASSIFY(reason.has_value(), "rejected");
    RC_ASSERT(c.same_value(text, text) == !reason.has_value());
  }));
}

// -- Examples: the limits of the implementation

TEST_CASE("simple_type_checker: a time has at most nine significant digits "
          "after the decimal point",
          "[validation][simple_type]") {
  expect_builtin(
      "dateTime",
      {"2020-01-02T03:04:05.123456789", "2020-01-02T03:04:05.1234567890"},
      {"2020-01-02T03:04:05.1234567891"});
  expect_builtin("time", {"03:04:05.000000000", "03:04:05.0000000000"},
                 {"03:04:05.0000000001"});
  expect_builtin("duration", {"PT0.123456789S", "PT0.1234567890S"},
                 {"PT0.1234567891S"});
}

TEST_CASE("simple_type_checker: a year and each number of a duration have at "
          "most nine digits",
          "[validation][simple_type]") {
  expect_builtin("gYear", {"123456789", "-123456789"},
                 {"1234567890", "-1234567890"});
  expect_builtin("date", {"123456789-01-01"}, {"1234567890-01-01"});
  expect_builtin("dateTime", {"123456789-01-01T00:00:00"},
                 {"1234567890-01-01T00:00:00"});
  expect_builtin("duration",
                 {"P123456789Y", "P123456789M", "P123456789D", "PT123456789H",
                  "PT123456789M", "PT123456789S"},
                 {"P1234567890Y", "P1234567890M", "P1234567890D",
                  "PT1234567890H", "PT1234567890M", "PT1234567890S"});
}

TEST_CASE("simple_type_checker: a number has at most 4096 digits",
          "[validation][simple_type]") {
  const std::string at_limit(4096, '7');
  const std::string over_limit(4097, '7');
  expect_builtin("decimal", {at_limit, "-" + at_limit},
                 {over_limit, "-" + over_limit});
  expect_builtin("integer", {at_limit, "+" + at_limit},
                 {over_limit, "-" + over_limit});
  expect_builtin("decimal",
                 {std::string(2048, '1') + "." + std::string(2048, '1')},
                 {std::string(2049, '1') + "." + std::string(2048, '1')});
}

TEST_CASE("simple_type_checker: a simple type without its definition is an "
          "error",
          "[validation][simple_type]") {
  const simple_type no_base{mine("r"), simple_type_variety::atomic, qname{},
                            facet_set{}};
  const simple_type no_item{mine("l"), simple_type_variety::list, qname{},
                            facet_set{}};
  const simple_type no_members{mine("u"), simple_type_variety::union_type,
                               qname{}, facet_set{}};
  CHECK_THROWS_AS(compile_in({no_base}, "r"), std::invalid_argument);
  CHECK_THROWS_AS(compile_in({no_item}, "l"), std::invalid_argument);
  CHECK_THROWS_AS(compile_in({no_members}, "u"), std::invalid_argument);
}

TEST_CASE("simple_type_checker: bounds on a type without an order are "
          "ignored",
          "[validation][simple_type]") {
  facet_set low;
  low.min_inclusive = "m";
  facet_set high;
  high.max_inclusive = "false";
  facet_set octets;
  octets.min_exclusive = "FF";
  expect_valid(restricted("string", low), {"a", "z"});
  expect_valid(restricted("boolean", high), {"true", "false"});
  expect_valid(restricted("hexBinary", octets), {"00", "FF"});
}

TEST_CASE("simple_type_checker: length facets on numbers and dates are "
          "ignored",
          "[validation][simple_type]") {
  facet_set exactly_two;
  exactly_two.length = 2;
  facet_set at_least_ten;
  at_least_ten.min_length = 10;
  expect_valid(restricted("int", exactly_two), {"1", "12345"});
  expect_valid(restricted("decimal", at_least_ten), {"1", "1.5"});
  expect_valid(restricted("date", exactly_two), {"2020-01-02"});
  expect_valid(restricted("dateTime", at_least_ten), {"2020-01-02T03:04:05"});
  expect_valid(restricted("boolean", exactly_two), {"true", "0"});
}

TEST_CASE("simple_type_checker: the std_regex engine matches bytes and does "
          "not know the XSD classes",
          "[validation][simple_type]") {
  simple_type_options std_regex;
  std_regex.pattern_engine = xb::validation_engine::std_regex;
  const auto restricted = [&](const std::string& base, facet_set facets) {
    return compile_in({restriction("r", xs(base), std::move(facets))}, "r",
                      std_regex);
  };
  const std::string e_acute = "\xC3\xA9"; // one code point, two bytes
  facet_set one_char;
  one_char.patterns = {"."};
  facet_set two_chars;
  two_chars.patterns = {".."};
  expect_invalid(restricted("string", one_char), {e_acute});
  expect_valid(restricted("string", two_chars), {e_acute});

  facet_set letters;
  letters.patterns = {"\\p{L}+"};
  CHECK_THROWS_AS(restricted("string", letters), std::invalid_argument);

  // XSD: a consonant is a letter of a-z that is not in [aeiou].  The engine
  // reads the subtraction in another way, so the checker refuses it.
  facet_set consonant;
  consonant.patterns = {"[a-z-[aeiou]]"};
  CHECK_THROWS_AS(restricted("string", consonant), std::invalid_argument);
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker: the RE2 engine matches code points and reads "
          "the XSD name classes as Unicode classes",
          "[validation][simple_type]") {
  const std::string e_acute = "\xC3\xA9";
  simple_type_options re2;
  re2.pattern_engine = xb::validation_engine::re2;
  facet_set one_char;
  one_char.patterns = {"."};
  facet_set name_start;
  name_start.patterns = {"\\i"};
  expect_valid(compile_in({restriction("r", xs("string"), one_char)}, "r", re2),
               {e_acute});
  expect_valid(
      compile_in({restriction("r", xs("string"), name_start)}, "r", re2),
      {e_acute});
}

TEST_CASE("simple_type_checker: \\W in a character class has the same "
          "meaning as \\W outside one, also for unassigned code points",
          "[validation][simple_type]") {
  simple_type_options re2;
  re2.pattern_engine = xb::validation_engine::re2;
  const auto checker = [&](const std::string& pattern) {
    facet_set f;
    f.patterns = {pattern};
    return compile_in({restriction("r", xs("string"), f)}, "r", re2);
  };
  const std::string unassigned = "\xCD\xB8"; // U+0378, category Cn
  for (const std::string pattern : {"\\W", "[\\W]", "[\\Wx]", "[x\\W\\d]"}) {
    INFO("pattern " << pattern);
    expect_valid(checker(pattern), {unassigned, "-", " "});
    expect_invalid(checker(pattern), {"a", "\xC3\xA9"});
  }
  expect_valid(checker("[\\Wx]"), {"x"});
  expect_valid(checker("[x\\W\\d]"), {"x", "5"});
  expect_valid(checker("[^\\W]"), {"a", "5", "\xC3\xA9"});
  expect_invalid(checker("[^\\W]"), {unassigned, "-"});
  // An engine has no intersection: the pattern is refused (fail closed).
  CHECK_THROWS_AS(checker("[^\\Wx]"), std::invalid_argument);
}
#endif

// -- Examples: the translation of XSD patterns

TEST_CASE("translate_xsd_pattern: the re2 dialect changes the XSD classes, "
          "the dot and the anchors, and the rest passes through",
          "[validation][simple_type]") {
  const auto to_re2 = [](std::string_view pattern) {
    return xb::translate_xsd_pattern(pattern, xb::pattern_dialect::re2);
  };
  CHECK(to_re2("\\d") == "[\\p{Nd}]");
  CHECK(to_re2("\\D") == "[^\\p{Nd}]");
  CHECK(to_re2("\\w") == "[\\p{L}\\p{M}\\p{N}\\p{S}]");
  CHECK(to_re2("\\W") == "[^\\p{L}\\p{M}\\p{N}\\p{S}]");
  // \W in a class: the class of RE2 for \p{C} has no unassigned code point,
  // so the class becomes an alternative.
  CHECK(to_re2("[\\W]") == "(?:[^\\p{L}\\p{M}\\p{N}\\p{S}])");
  CHECK(to_re2("[a\\W]") == "(?:[a]|[^\\p{L}\\p{M}\\p{N}\\p{S}])");
  CHECK(to_re2("[^\\W]") == "[\\p{L}\\p{M}\\p{N}\\p{S}]");
  CHECK_THROWS_AS(to_re2("[^a\\W]"), std::invalid_argument);
  CHECK(to_re2("\\s") == "[\\x{9}-\\x{A}\\x{D}\\x{20}]");
  CHECK(to_re2("\\S").starts_with("[^\\x{9}-\\x{A}"));
  CHECK(to_re2("[\\d]") == "[\\p{Nd}]");
  CHECK(to_re2("[^\\D]") == "[^\\P{Nd}]");
  CHECK(to_re2("a+(b|c){2,3}\\p{L}") == "a+(b|c){2,3}\\p{L}");
  // The name classes have the XML 1.0 ranges, with the colon.
  const auto name_start = to_re2("\\i");
  CHECK(name_start.starts_with("[\\x{3A}\\x{41}-\\x{5A}\\x{5F}"));
  CHECK(name_start.ends_with("\\x{10000}-\\x{EFFFF}]"));
  const auto not_name_start = to_re2("\\I");
  CHECK(not_name_start.starts_with("[^\\x{3A}"));
  const auto in_class = to_re2("[\\I]");
  CHECK(in_class.starts_with("[\\x{0}-\\x{39}\\x{3B}-\\x{40}"));
  // The complement has no surrogate and ends at the last code point.
  CHECK(in_class.find("\\x{D800}") == std::string::npos);
  CHECK(in_class.find("\\x{E000}-\\x{F8FF}") != std::string::npos);
  CHECK(in_class.ends_with("\\x{F0000}-\\x{10FFFF}]"));
  CHECK(to_re2("\\c").starts_with("[\\x{2D}-\\x{2E}"));
  // The dot, and the anchors outside a class.
  CHECK(to_re2("a.b") == "a[^\\n\\r]b");
  CHECK(to_re2("^a$") == "\\^a\\$");
  CHECK(to_re2("[.^$a]") == "[.^$a]");
  CHECK(to_re2("[^.$]") == "[^.$]");
  CHECK(to_re2("\\.\\^\\$") == "\\.\\^\\$");
  CHECK(to_re2("[a]$") == "[a]\\$");
  // An escaped backslash does not start an escape.
  CHECK(to_re2("\\\\i") == "\\\\i");
  CHECK(to_re2("\\\\.") == "\\\\[^\\n\\r]");
  // A backslash at the end stays.
  CHECK(to_re2("a\\") == "a\\");
  CHECK(to_re2("") == "");
}

TEST_CASE("pattern_dialect_of maps each engine to its dialect",
          "[validation][simple_type]") {
  CHECK(xb::pattern_dialect_of(xb::validation_engine::re2) ==
        xb::pattern_dialect::re2);
  CHECK(xb::pattern_dialect_of(xb::validation_engine::std_regex) ==
        xb::pattern_dialect::std_regex);
}

TEST_CASE("translate_checked: a class subtraction has one refusal for each "
          "dialect, and any other pattern has the plain translation",
          "[validation][simple_type]") {
  const std::string subtraction = "[a-z-[aeiou]]";
  const std::string plain = "a\\d.";
  std::string first_message;
  for (const auto dialect :
       {xb::pattern_dialect::re2, xb::pattern_dialect::std_regex}) {
    CHECK(xb::translate_checked(plain, dialect) ==
          xb::translate_xsd_pattern(plain, dialect));
    try {
      (void)xb::translate_checked(subtraction, dialect);
      FAIL("the subtraction must be refused");
    } catch (const std::invalid_argument& e) {
      if (first_message.empty()) { first_message = e.what(); }
      CHECK(std::string(e.what()) == first_message);
      CHECK(first_message.find(subtraction) != std::string::npos);
      CHECK(first_message.find("subtraction") != std::string::npos);
    }
  }
}

TEST_CASE("translate_xsd_pattern: the std_regex dialect has ASCII classes "
          "with two-digit escapes",
          "[validation][simple_type]") {
  using xb::pattern_dialect;
  using xb::translate_xsd_pattern;
  const auto dialect = pattern_dialect::std_regex;
  CHECK(translate_xsd_pattern("\\d", dialect) == "[\\x30-\\x39]");
  CHECK(translate_xsd_pattern("\\D", dialect) == "[^\\x30-\\x39]");
  CHECK(translate_xsd_pattern("[\\D]", dialect) == "[\\x00-\\x2F\\x3A-\\x7F]");
  CHECK(translate_xsd_pattern("\\i", dialect) ==
        "[\\x3A\\x41-\\x5A\\x5F\\x61-\\x7A]");
  CHECK(translate_xsd_pattern("\\s", dialect) == "[\\x09-\\x0A\\x0D\\x20]");
  CHECK(translate_xsd_pattern("\\S", dialect) == "[^\\x09-\\x0A\\x0D\\x20]");
  CHECK(translate_xsd_pattern("[\\S]", dialect) ==
        "[\\x00-\\x08\\x0B-\\x0C\\x0E-\\x1F\\x21-\\x7F]");
  CHECK(translate_xsd_pattern("a.$", dialect) == "a[^\\n\\r]\\$");
  CHECK(translate_xsd_pattern("\\w", dialect) ==
        "[\\x24\\x2B\\x30-\\x39\\x3C-\\x3E\\x41-\\x5A\\x5E\\x60-"
        "\\x7A\\x7C\\x7E]");
}

// -- Examples: the interface

namespace {

  template <class T, class = void>
  struct names_impl : std::false_type {};

  template <class T>
  struct names_impl<T, std::void_t<typename T::impl>> : std::true_type {};

} // namespace

TEST_CASE("simple_type_checker: the compiled representation is not part of "
          "the interface",
          "[validation][simple_type]") {
  static_assert(!names_impl<simple_type_checker>::value,
                "The type impl must be private.");
  static_assert(
      !std::is_constructible_v<simple_type_checker, std::shared_ptr<const int>>,
      "Only compile_simple_type makes a checker.");
  CHECK(true);
}

TEST_CASE("simple_type_checker: a text with an invalid UTF-8 sequence or a "
          "NUL byte is checked without a throw",
          "[validation][simple_type]") {
  const std::vector<std::string> texts = {"\xC3(", "\xFF\xFE", "\xE2\x82",
                                          std::string("a\0b", 3),
                                          std::string(1, '\0')};
  for (const auto& c : type_pool()) {
    for (const auto& t : texts) {
      CHECK_NOTHROW(c.check(t));
      CHECK_NOTHROW(c.same_value(t, t));
    }
  }
}

// -- Laws: the partial order of dates, times and durations
//
// The reference below follows the text of XSD 1.1.  A date or time with a
// zone is a point on the time line.  One without a zone stands for the
// interval of 14 hours before to 14 hours after its local time.  Two values
// are ordered when their intervals do not meet.  The probes read the order
// from the four bound facets only, so the laws also hold for the facets.

namespace {

  constexpr std::int64_t hour_ms = 3600LL * 1000;
  constexpr std::int64_t day_ms = 24 * hour_ms;
  constexpr std::int64_t fourteen_hours_ms = 14 * hour_ms;

  enum class temporal_kind { date_time, date, time };

  const char*
  type_name(temporal_kind k) {
    switch (k) {
      case temporal_kind::date_time:
        return "dateTime";
      case temporal_kind::date:
        return "date";
      default:
        return "time";
    }
  }

  struct moment {
    std::int64_t local_ms = 0;
    std::optional<int> zone; // minutes
  };

  int
  sign_of(std::int64_t x) {
    return x < 0 ? -1 : (x > 0 ? 1 : 0);
  }

  std::int64_t
  utc_ms(const moment& m) {
    return m.local_ms - *m.zone * 60000LL;
  }

  std::optional<int>
  reverse(const std::optional<int>& order) {
    return order ? std::optional<int>(-*order) : std::nullopt;
  }

  // The XSD order of two moments.  std::nullopt means unordered.
  std::optional<int>
  reference_order(const moment& a, const moment& b) {
    if (a.zone && b.zone) {
      return sign_of(utc_ms(a) - utc_ms(b));
    } else if (!a.zone && !b.zone) {
      return sign_of(a.local_ms - b.local_ms);
    } else if (!a.zone) {
      const auto point = utc_ms(b);
      if (a.local_ms + fourteen_hours_ms < point) {
        return -1;
      } else if (a.local_ms - fourteen_hours_ms > point) {
        return 1;
      } else {
        return std::nullopt;
      }
    } else {
      return reverse(reference_order(b, a));
    }
  }

  std::int64_t
  floor_div(std::int64_t a, std::int64_t b) {
    return a / b - ((a % b != 0 && (a < 0) != (b < 0)) ? 1 : 0);
  }

  std::string
  fraction_text(std::int64_t ms) {
    if (ms == 0) return "";
    std::string digits = std::to_string(ms);
    digits.insert(0, 3 - digits.size(), '0');
    digits.erase(digits.find_last_not_of('0') + 1);
    return "." + digits;
  }

  std::string
  moment_text(temporal_kind k, const moment& m, int zone_style) {
    using namespace std::chrono;
    const std::int64_t days = floor_div(m.local_ms, day_ms);
    const std::int64_t rest = m.local_ms - days * day_ms;
    const year_month_day civil{sys_days{std::chrono::days{days}}};
    const std::string date = year_text(static_cast<int>(civil.year())) + "-" +
                             two(static_cast<unsigned>(civil.month())) + "-" +
                             two(static_cast<unsigned>(civil.day()));
    const std::string clock = two(static_cast<unsigned>(rest / hour_ms)) + ":" +
                              two(static_cast<unsigned>(rest / 60000 % 60)) +
                              ":" +
                              two(static_cast<unsigned>(rest / 1000 % 60)) +
                              fraction_text(rest % 1000);
    const std::string zone = m.zone ? zone_text(*m.zone, zone_style) : "";
    switch (k) {
      case temporal_kind::date_time:
        return date + "T" + clock + zone;
      case temporal_kind::date:
        return date + zone;
      default:
        return clock + zone;
    }
  }

  rc::Gen<std::optional<int>>
  gen_optional_zone() {
    return rc::gen::oneOf(
        rc::gen::just(std::optional<int>()),
        rc::gen::map(gen_zone(), [](int z) { return std::optional<int>(z); }));
  }

  rc::Gen<moment>
  gen_moment(temporal_kind k) {
    return rc::gen::map(
        rc::gen::tuple(
            gen_ymd(), rc::gen::inRange<std::int64_t>(0, 24),
            rc::gen::inRange<std::int64_t>(0, 60),
            rc::gen::inRange<std::int64_t>(0, 60),
            rc::gen::element<std::int64_t>(0, 0, 0, 1, 120, 500, 999),
            gen_optional_zone()),
        [k](std::tuple<ymd, std::int64_t, std::int64_t, std::int64_t,
                       std::int64_t, std::optional<int>>
                t) {
          using namespace std::chrono;
          const auto& [d, h, m, s, ms, zone] = t;
          const std::int64_t days =
              sys_days{year{d.year} / month{d.month} / std::chrono::day{d.day}}
                  .time_since_epoch()
                  .count();
          const std::int64_t clock = h * hour_ms + m * 60000 + s * 1000 + ms;
          switch (k) {
            case temporal_kind::date_time:
              return moment{days * day_ms + clock, zone};
            case temporal_kind::date:
              return moment{days * day_ms, zone};
            default:
              return moment{clock, zone};
          }
        });
  }

  // A moment that is often at the limit of 14 hours from another one.
  rc::Gen<moment>
  gen_moment_near(temporal_kind k, const moment& a) {
    const std::vector<std::int64_t> deltas =
        k == temporal_kind::date
            ? std::vector<std::int64_t>{0, 0, day_ms, -day_ms, 2 * day_ms}
            : std::vector<std::int64_t>{0,
                                        0,
                                        1,
                                        -1,
                                        1000,
                                        -1000,
                                        60000,
                                        hour_ms,
                                        -hour_ms,
                                        fourteen_hours_ms,
                                        -fourteen_hours_ms,
                                        fourteen_hours_ms + 1,
                                        -fourteen_hours_ms - 1,
                                        fourteen_hours_ms - 1,
                                        1 - fourteen_hours_ms,
                                        day_ms,
                                        -day_ms};
    const auto zones =
        rc::gen::oneOf(gen_optional_zone(), rc::gen::just(a.zone),
                       rc::gen::just(std::optional<int>(840)),
                       rc::gen::just(std::optional<int>(-840)),
                       rc::gen::just(std::optional<int>(0)));
    // The same instant in another zone: a date time that is equal.
    const auto same_instant = rc::gen::map(gen_zone(), [k, a](int z) {
      return k == temporal_kind::date_time && a.zone
                 ? moment{utc_ms(a) + z * 60000LL, z}
                 : a;
    });
    return rc::gen::oneOf(
        gen_moment(k), same_instant,
        rc::gen::map(rc::gen::pair(rc::gen::elementOf(deltas), zones),
                     [k, a](std::pair<std::int64_t, std::optional<int>> p) {
                       std::int64_t local = a.local_ms + p.first;
                       if (k == temporal_kind::time) {
                         local = ((local % day_ms) + day_ms) % day_ms;
                       }
                       return moment{local, p.second};
                     }));
  }

  // -- Probes: the order that the four bound facets show

  facet_set
  one_bound(std::optional<std::string> facet_set::* which,
            const std::string& bound) {
    facet_set f;
    f.*which = bound;
    return f;
  }

  // The order of text a against text b, read through the facets.  The
  // result is -1 (a below b), 0 (the same value), 1 (a above b), or
  // std::nullopt (unordered).  The four facets must agree with each other.
  std::optional<int>
  library_order(const std::string& type, const std::string& a,
                const std::string& b) {
    const bool ge =
        ok(restricted(type, one_bound(&facet_set::min_inclusive, b)), a);
    const bool le =
        ok(restricted(type, one_bound(&facet_set::max_inclusive, b)), a);
    const bool gt =
        ok(restricted(type, one_bound(&facet_set::min_exclusive, b)), a);
    const bool lt =
        ok(restricted(type, one_bound(&facet_set::max_exclusive, b)), a);
    RC_ASSERT(!(gt && lt));
    RC_ASSERT(ge == (gt || (ge && le)));
    RC_ASSERT(le == (lt || (ge && le)));
    if (ge && le) {
      return 0;
    } else if (gt) {
      return 1;
    } else if (lt) {
      return -1;
    } else {
      return std::nullopt;
    }
  }

  // The laws of a partial order, for three texts of one type.
  void
  check_order_laws(const std::string& type, const std::string& a,
                   const std::string& b, const std::string& c,
                   const std::optional<int>& expected_ab) {
    const auto ab = library_order(type, a, b);
    const auto ba = library_order(type, b, a);
    const auto ac = library_order(type, a, c);
    const auto bc = library_order(type, b, c);
    RC_ASSERT(ab == expected_ab);
    RC_ASSERT(ba == reverse(ab));
    RC_ASSERT(builtin(type).same_value(a, b) == (ab == std::optional<int>(0)));
    if (ab && bc && *ab <= 0 && *bc <= 0) {
      RC_ASSERT(ac.has_value());
      RC_ASSERT(*ac == ((*ab < 0 || *bc < 0) ? -1 : 0));
    }
    if (ab && bc && *ab >= 0 && *bc >= 0) {
      RC_ASSERT(ac.has_value());
      RC_ASSERT(*ac == ((*ab > 0 || *bc > 0) ? 1 : 0));
    }
    if (ab == std::optional<int>(0)) {
      RC_ASSERT(library_order(type, c, a) == library_order(type, c, b));
    }
  }

} // namespace

TEST_CASE("simple_type_checker law: dates and times are ordered by the XSD "
          "partial order",
          "[validation][simple_type][property]") {
  std::size_t ordered = 0;
  std::size_t unordered = 0;
  std::size_t equal = 0;
  CHECK(rc::check([&] {
    const auto k = *rc::gen::element(temporal_kind::date_time,
                                     temporal_kind::date, temporal_kind::time);
    const auto a = *gen_moment(k);
    const auto b = *gen_moment_near(k, a);
    const auto c = *gen_moment_near(k, b);
    const int style = *rc::gen::inRange(0, 3);
    const auto ta = moment_text(k, a, style);
    const auto tb = moment_text(k, b, style);
    const auto tc = moment_text(k, c, style);
    RC_LOG() << type_name(k) << " a [" << ta << "] b [" << tb << "] c [" << tc
             << "]\n";
    const auto expected = reference_order(a, b);
    RC_CLASSIFY(!expected, "unordered");
    RC_CLASSIFY(expected == std::optional<int>(0), "equal");
    if (!expected) {
      ++unordered;
    } else if (*expected == 0) {
      ++equal;
    } else {
      ++ordered;
    }
    check_order_laws(type_name(k), ta, tb, tc, expected);
  }));
  CHECK(ordered > 0);
  CHECK(unordered > 0);
  CHECK(equal > 0);
}

namespace {

  // A duration: a month count and a second count, both without a sign, and
  // one sign for both.
  struct duration_parts {
    bool negative = false;
    std::int64_t months = 0;
    std::int64_t seconds = 0;
  };

  std::string
  duration_text(const duration_parts& d, int style) {
    std::string months;
    if (d.months > 0 && (style & 1) != 0) {
      months = std::to_string(d.months) + "M";
    } else if (d.months > 0) {
      months = (d.months / 12 > 0 ? std::to_string(d.months / 12) + "Y" : "") +
               (d.months % 12 > 0 ? std::to_string(d.months % 12) + "M" : "");
    }
    std::string seconds;
    if (d.seconds > 0 && (style & 2) != 0) {
      seconds = "T" + std::to_string(d.seconds) + "S";
    } else if (d.seconds > 0) {
      const auto days = d.seconds / 86400;
      const auto h = d.seconds / 3600 % 24;
      const auto m = d.seconds / 60 % 60;
      const auto sec = d.seconds % 60;
      seconds = (days > 0 ? std::to_string(days) + "D" : "") +
                (h + m + sec > 0 ? "T" : "") +
                (h > 0 ? std::to_string(h) + "H" : "") +
                (m > 0 ? std::to_string(m) + "M" : "") +
                (sec > 0 ? std::to_string(sec) + "S" : "");
    }
    const std::string body = months + seconds;
    return std::string(d.negative ? "-P" : "P") + (body.empty() ? "0D" : body);
  }

  // The four reference dates of XSD 1.1, as year and month.
  constexpr std::array<std::pair<int, unsigned>, 4> reference_months = {
      {{1696, 9}, {1697, 2}, {1903, 3}, {1903, 7}}};

  // The seconds since 1970 of the first day of a reference month, plus the
  // duration.
  std::int64_t
  reference_instant(std::pair<int, unsigned> ym, std::int64_t months,
                    std::int64_t seconds) {
    using namespace std::chrono;
    year_month moved{year{ym.first}, month{ym.second}};
    moved += std::chrono::months{static_cast<int>(months)};
    const sys_days first{moved / 1};
    return first.time_since_epoch().count() * 86400 + seconds;
  }

  std::optional<int>
  reference_duration_order(const duration_parts& a, const duration_parts& b) {
    const std::int64_t sign_a = a.negative ? -1 : 1;
    const std::int64_t sign_b = b.negative ? -1 : 1;
    if (sign_a * a.months == sign_b * b.months &&
        sign_a * a.seconds == sign_b * b.seconds) {
      return 0;
    } else {
      int below = 0;
      int above = 0;
      for (const auto& ym : reference_months) {
        const auto x =
            reference_instant(ym, sign_a * a.months, sign_a * a.seconds);
        const auto y =
            reference_instant(ym, sign_b * b.months, sign_b * b.seconds);
        below += x < y ? 1 : 0;
        above += x > y ? 1 : 0;
      }
      return below == 4 ? std::optional<int>(-1)
                        : (above == 4 ? std::optional<int>(1) : std::nullopt);
    }
  }

  rc::Gen<duration_parts>
  gen_duration() {
    return rc::gen::map(
        rc::gen::tuple(
            rc::gen::arbitrary<bool>(),
            rc::gen::oneOf(rc::gen::inRange<std::int64_t>(0, 30),
                           rc::gen::element<std::int64_t>(0, 1, 12, 13)),
            rc::gen::oneOf(rc::gen::inRange<std::int64_t>(0, 100000),
                           rc::gen::element<std::int64_t>(
                               0, 86400, 28 * 86400, 29 * 86400, 30 * 86400,
                               31 * 86400, 59 * 86400, 61 * 86400, 365 * 86400,
                               366 * 86400, 7 * 86400, 3600))),
        [](std::tuple<bool, std::int64_t, std::int64_t> t) {
          return duration_parts{std::get<0>(t), std::get<1>(t), std::get<2>(t)};
        });
  }

  rc::Gen<duration_parts>
  gen_duration_near(const duration_parts& a) {
    const std::vector<std::int64_t> month_deltas = {0, 0, 1, -1, 12, -12};
    const std::vector<std::int64_t> second_deltas = {
        0,         0,          1,          -1,         86400,      -86400,
        2 * 86400, -2 * 86400, 28 * 86400, 30 * 86400, 31 * 86400, 3600};
    // A month traded for days: the two are ordered only when the days are
    // few or many.
    const auto traded = rc::gen::map(
        rc::gen::tuple(rc::gen::element<std::int64_t>(1, -1, 2, 12),
                       rc::gen::element<std::int64_t>(27, 28, 29, 30, 31, 32)),
        [a](std::tuple<std::int64_t, std::int64_t> t) {
          const auto [months, days] = t;
          return duration_parts{
              a.negative, std::max<std::int64_t>(0, a.months + months),
              std::max<std::int64_t>(0, a.seconds - months * days * 86400)};
        });
    return rc::gen::oneOf(
        gen_duration(), rc::gen::just(a), traded,
        rc::gen::map(rc::gen::tuple(rc::gen::elementOf(month_deltas),
                                    rc::gen::elementOf(second_deltas),
                                    rc::gen::arbitrary<bool>()),
                     [a](std::tuple<std::int64_t, std::int64_t, bool> t) {
                       return duration_parts{
                           std::get<2>(t),
                           std::max<std::int64_t>(0, a.months + std::get<0>(t)),
                           std::max<std::int64_t>(0,
                                                  a.seconds + std::get<1>(t))};
                     }));
  }

} // namespace

TEST_CASE("simple_type_checker law: durations are ordered by the four "
          "reference dates of XSD",
          "[validation][simple_type][property]") {
  std::size_t ordered = 0;
  std::size_t unordered = 0;
  std::size_t equal = 0;
  CHECK(rc::check([&] {
    const auto a = *gen_duration();
    const auto b = *gen_duration_near(a);
    const auto c = *gen_duration_near(b);
    const int style = *rc::gen::inRange(0, 4);
    const auto ta = duration_text(a, style);
    const auto tb = duration_text(b, style);
    const auto tc = duration_text(c, style);
    RC_LOG() << "a [" << ta << "] b [" << tb << "] c [" << tc << "]\n";
    const auto expected = reference_duration_order(a, b);
    RC_CLASSIFY(!expected, "unordered");
    RC_CLASSIFY(expected == std::optional<int>(0), "equal");
    if (!expected) {
      ++unordered;
    } else if (*expected == 0) {
      ++equal;
    } else {
      ++ordered;
    }
    check_order_laws("duration", ta, tb, tc, expected);
  }));
  CHECK(ordered > 0);
  CHECK(unordered > 0);
  CHECK(equal > 0);
}

TEST_CASE("simple_type_checker law: a year and a month are ordered by the "
          "calendar",
          "[validation][simple_type][property]") {
  CHECK(rc::check([] {
    const auto year_a = *gen_year();
    const auto year_b = *gen_year();
    const auto month_a = *rc::gen::inRange(1, 13);
    const auto month_b = *rc::gen::inRange(1, 13);
    RC_LOG() << year_a << " " << year_b << "\n";
    const auto sign = [](int x) { return x < 0 ? -1 : (x > 0 ? 1 : 0); };
    const auto text = [](int y, int m) {
      return year_text(y) + "-" + two(static_cast<unsigned>(m));
    };
    RC_ASSERT(library_order("gYear", year_text(year_a), year_text(year_b)) ==
              std::optional<int>(sign(year_a - year_b)));
    RC_ASSERT(library_order("gYearMonth", text(year_a, month_a),
                            text(year_b, month_b)) ==
              std::optional<int>(
                  sign((year_a * 12 + month_a) - (year_b * 12 + month_b))));
  }));
}

// -- Laws: texts of one value

namespace {

  // The forms of each value of one type.  All forms of a class are the same
  // value.  Forms of two classes are two values.
  struct value_classes {
    std::string label;
    simple_type_checker checker;
    bool collapses; // a space around a form does not change the value
    std::vector<std::vector<std::string>> classes;
  };

  const std::vector<value_classes>&
  all_value_classes() {
    static const std::vector<value_classes> table = [] {
      auto set = schema_of({list_of("ints", xs("int")),
                            union_of("u", {xs("int"), xs("boolean")})});
      std::vector<value_classes> out;
      const auto add = [&](const std::string& type, bool collapses,
                           std::vector<std::vector<std::string>> classes) {
        out.push_back({type, builtin(type), collapses, std::move(classes)});
      };
      add("boolean", true, {{"true", "1"}, {"false", "0"}});
      add("decimal", true,
          {{"1", "+1", "01", "1.0", "1.000", "+001.0"},
           {"0", "-0", "+0", "0.0", ".0", "0."},
           {"-12.5", "-12.50", "-012.500"}});
      add("integer", true,
          {{"7", "+7", "007"}, {"-7", "-007"}, {"0", "-0", "+00"}});
      add("double", true,
          {{"1", "1.0", "1e0", "1.0E0", "+1", "0.1e1", "10e-1"},
           {"2.5", "25e-1", "0.25E1"},
           {"INF"},
           {"-INF"}});
      add("float", true, {{"1.5", "1.50", "15e-1"}, {"2", "2.0"}});
      add("hexBinary", true,
          {{"0AFF", "0aff", "0aFf"}, {"00"}, {""}, {"FF00", "ff00"}});
      add("base64Binary", true,
          {{"QUJD", "QU JD", " Q U J D "}, {"QQ==", "Q Q = ="}, {"QUI="}});
      add("duration", true,
          {{"P1D", "PT24H", "PT1440M", "PT86400S", "P0Y1D"},
           {"P1Y", "P12M", "P0Y12M"},
           {"P1M"},
           {"-P1D", "-PT24H"},
           {"P0D", "PT0S", "-P0D", "P0Y"}});
      add("dayTimeDuration", true,
          {{"P1D", "PT24H"}, {"PT1S", "PT1.0S", "PT1.000S"}});
      add("dateTime", true,
          {{"2020-01-02T03:04:05Z", "2020-01-02T03:04:05+00:00",
            "2020-01-02T03:04:05-00:00", "2020-01-02T04:04:05+01:00",
            "2020-01-01T22:04:05-05:00", "2020-01-02T03:04:05.0Z",
            "2020-01-02T03:04:05.000Z"},
           {"2020-01-02T03:04:05"},
           {"2020-01-02T03:04:05.5Z", "2020-01-02T03:04:05.50Z"}});
      add("date", true,
          {{"2020-01-02Z", "2020-01-02+00:00", "2020-01-02-00:00"},
           {"2020-01-02"},
           {"2020-01-02+05:00"},
           {"2020-01-02+05:30"}});
      add("time", true,
          {{"03:04:05Z", "03:04:05+00:00", "04:04:05+01:00"},
           {"03:04:05"},
           {"03:04:05.5Z", "03:04:05.50Z"}});
      add("gYear", true, {{"2020", "2020"}, {"2020Z", "2020+00:00"}, {"2021"}});
      add("gMonthDay", true, {{"--05-17"}, {"--05-18"}});
      add("token", true, {{"a b", "  a   b ", "a\tb"}, {"ab"}});
      add("string", false, {{"a b"}, {"a  b"}, {" a b"}});
      out.push_back(
          {"list of int",
           compile_simple_type(set, mine("ints")),
           true,
           {{"1 2", "01  +2", " 1\t2\n"}, {"2 1"}, {"1"}, {"1 2 3"}}});
      out.push_back({"union of int and boolean",
                     compile_simple_type(set, mine("u")),
                     true,
                     {{"1", "+1", " 001 "}, {"true"}, {"false"}, {"0", "-0"}}});
      return out;
    }();
    return table;
  }

} // namespace

TEST_CASE("simple_type_checker law: texts of one value are the same value, "
          "texts of two values are not",
          "[validation][simple_type][property]") {
  std::size_t same = 0;
  std::size_t different = 0;
  CHECK(rc::check([&] {
    const auto& t = *rc::gen::elementOf(all_value_classes());
    const auto i = *rc::gen::inRange<std::size_t>(0, t.classes.size());
    const auto j = *rc::gen::oneOf(
        rc::gen::just(i), rc::gen::inRange<std::size_t>(0, t.classes.size()));
    const auto& forms_a = t.classes[i];
    const auto& forms_b = t.classes[j];
    const auto pad = [&](const std::string& form) {
      return t.collapses ? *gen_space() + form + *gen_space() : form;
    };
    const auto a = pad(*rc::gen::elementOf(forms_a));
    const auto b = pad(*rc::gen::elementOf(forms_b));
    RC_LOG() << t.label << " a [" << a << "] b [" << b << "]\n";
    RC_CLASSIFY(i == j, "same class");
    RC_ASSERT(ok(t.checker, a));
    RC_ASSERT(ok(t.checker, b));
    RC_ASSERT(t.checker.same_value(a, b) == (i == j));
    RC_ASSERT(t.checker.same_value(b, a) == (i == j));
    (i == j ? same : different)++;
  }));
  CHECK(same > 0);
  CHECK(different > 0);
}

TEST_CASE("simple_type_checker law: same_value is transitive",
          "[validation][simple_type][property]") {
  std::size_t chains = 0;
  CHECK(rc::check([&] {
    const auto& t = *rc::gen::elementOf(all_value_classes());
    const auto pick = [&] {
      const auto& forms = *rc::gen::elementOf(t.classes);
      return *rc::gen::elementOf(forms);
    };
    const auto a = pick();
    const auto b = pick();
    const auto c = pick();
    RC_LOG() << t.label << " [" << a << "] [" << b << "] [" << c << "]\n";
    const bool premise =
        t.checker.same_value(a, b) && t.checker.same_value(b, c);
    RC_CLASSIFY(premise, "a = b = c");
    if (premise) {
      ++chains;
      RC_ASSERT(t.checker.same_value(a, c));
    }
  }));
  CHECK(chains > 0);
}

TEST_CASE("simple_type_checker law: same_value is reflexive on valid values "
          "and symmetric over the corpus",
          "[validation][simple_type][property]") {
  std::size_t equal_pairs = 0;
  CHECK(rc::check([&] {
    const auto& c = *rc::gen::elementOf(type_pool());
    const auto a = *gen_pool_text();
    const auto b = *rc::gen::oneOf(gen_pool_text(), rc::gen::just(a));
    RC_LOG() << "a [" << a << "] b [" << b << "]\n";
    const bool valid = ok(c, a);
    RC_CLASSIFY(valid, "valid");
    RC_ASSERT(c.same_value(a, a) == valid);
    RC_ASSERT(c.same_value(a, b) == c.same_value(b, a));
    if (c.same_value(a, b)) {
      RC_ASSERT(ok(c, a) && ok(c, b));
      ++equal_pairs;
    }
  }));
  CHECK(equal_pairs > 0);
}

// -- Laws: check over text of every kind

TEST_CASE("simple_type_checker law: check never throws and gives a reason "
          "exactly when the text is rejected, for valid, near-valid and "
          "random text",
          "[validation][simple_type][property]") {
  std::size_t valid_texts = 0;
  std::size_t rejected_texts = 0;
  CHECK(rc::check([&] {
    const auto& c = *rc::gen::elementOf(type_pool());
    const auto& classes = *rc::gen::elementOf(all_value_classes());
    const auto text = *rc::gen::oneOf(
        gen_pool_text(),
        rc::gen::container<std::string>(rc::gen::arbitrary<char>()),
        rc::gen::map(rc::gen::elementOf(classes.classes),
                     [](const std::vector<std::string>& forms) {
                       return forms.front();
                     }),
        rc::gen::element<std::string>("1", "true", "2020-01-02", "PT1H", "QUJD",
                                      "0AFF", "a b", "7"));
    const auto reason = c.check(text);
    if (reason) { RC_ASSERT(!reason->empty()); }
    RC_CLASSIFY(reason.has_value(), "rejected");
    RC_ASSERT(c.same_value(text, text) == !reason.has_value());
    (reason ? rejected_texts : valid_texts)++;
  }));
  CHECK(valid_texts > 0);
  CHECK(rejected_texts > 0);
}

// -- Laws: patterns
//
// A pattern is built as a tree of expressions.  The reference matcher walks
// the tree and does not use any regular-expression engine.  The tree is also
// written as the text of an XSD pattern, which the checker compiles.
//
// Law: for each expression and each text, the checker accepts the text exactly
// when the reference matcher does.  The expressions have:
//   - characters, the escaped metacharacters ( ) { | * ? [ ] and the
//     backslash, the escapes \n and \t, the XSD classes, and (for RE2) the
//     property escapes \p{Nd}, \P{L} and others, each with a meaning that is
//     written here by hand;
//   - empty branches ("a|") and empty groups ("()");
//   - for RE2, characters with two, three and four bytes in UTF-8 (U+00E9,
//     U+20AC, U+1F600).  The reference reads code points.
// The law has a share of members and of non-members of at least one in ten
// (the generators do not build only matching or only failing texts).

namespace {

  enum class re_kind {
    empty,
    literal,
    set,
    concat,
    alternation,
    optional,
    star,
    plus,
    repeat
  };

  struct re_node;
  using re_ptr = std::shared_ptr<const re_node>;

  // The reference reads the text as code points (the RE2 engine reads UTF-8;
  // the std_regex engine reads bytes, so its texts have ASCII characters
  // only, and a byte is a code point).
  struct re_node {
    re_kind kind = re_kind::literal;
    char32_t letter = U'a';                // literal
    std::string source;                    // set: the text in the pattern
    std::function<bool(char32_t)> accepts; // set
    std::vector<re_ptr> parts;             // the operands
    int low = 0;                           // repeat
    int high = 0;                          // repeat; -1 means no limit
  };

  // The characters of the texts that the tests build: the characters that
  // show the XSD meaning of '.', '^', '$', \s, \d, \w, \i and \c.  The form
  // feed and the vertical tab are white space for the engines, but not for
  // XSD.
  // The alphabet has the characters that an XSD pattern escapes, too:
  // ( ) { | * ? [ ] and the backslash.  ('|' is a math symbol, category Sm.)
  const std::u32string ascii_alphabet = U"abcd1-_.:\n\r AB$^\t\f\v(){|*?[]\\";
  // U+00E9 is a letter, U+0663 is a decimal digit (Nd), and U+0378 is not
  // assigned (Cn).  Each has two bytes in UTF-8.  U+20AC (the euro sign,
  // category Sc) has three bytes, and U+1F600 (a face, category So) has four.
  const std::u32string unicode_alphabet =
      ascii_alphabet + U"é٣͸€\U0001F600";

  const std::u32string&
  alphabet_of(xb::validation_engine engine) {
    return engine == xb::validation_engine::re2 ? unicode_alphabet
                                                : ascii_alphabet;
  }

  std::string
  to_utf8(const std::u32string& text) {
    std::string out;
    for (const char32_t c : text) {
      if (c < 0x80) {
        out += static_cast<char>(c);
      } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
      } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
      } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
      }
    }
    return out;
  }

  bool
  is_letter(char32_t c) {
    return (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z') || c == 0xE9;
  }

  bool
  is_ascii_digit(char32_t c) {
    return c >= U'0' && c <= U'9';
  }

  // The category Nd: the ASCII digits and the Arabic-Indic digit three.
  bool
  is_decimal_digit(char32_t c) {
    return is_ascii_digit(c) || c == 0x663;
  }

  // XSD \i: a name-start character (XML 1.0), with the colon.  (U+0663 is in
  // the range 37F-1FFF.)
  bool
  is_name_start(char32_t c) {
    return is_letter(c) || c == U'_' || c == U':' || c >= 0xC0;
  }

  // XSD \c: a name character.
  bool
  is_name_char(char32_t c) {
    return is_name_start(c) || is_decimal_digit(c) || c == U'.' || c == U'-';
  }

  // The category S in the alphabet: $ (Sc), ^ (Sk), | (Sm), the euro sign
  // (Sc) and the face (So).
  bool
  is_symbol(char32_t c) {
    return c == U'$' || c == U'^' || c == U'|' || c == 0x20AC || c == 0x1F600;
  }

  // XSD \w: each character except the categories P, Z and C.  In the
  // alphabet, these are the letters, the decimal digits and the symbols.
  bool
  is_word_char(char32_t c) {
    return is_letter(c) || is_decimal_digit(c) || is_symbol(c);
  }

  // XSD \s: the space, the tab, the line feed and the carriage return.
  bool
  is_xsd_space(char32_t c) {
    return c == U' ' || c == U'\t' || c == U'\n' || c == U'\r';
  }

  struct set_choice {
    const char* source;
    std::function<bool(char32_t)> accepts;
  };

  // The set that has exactly one character.
  std::function<bool(char32_t)>
  only(char32_t letter) {
    return [letter](char32_t c) { return c == letter; };
  }

  // The escapes of the metacharacters, the escapes \n and \t, and a class
  // that has an escaped bracket.  The meaning is written by hand here; the
  // pattern engine does not give it.
  const std::vector<set_choice>&
  escape_choices() {
    static const std::vector<set_choice> table = {
        {"\\(", only(U'(')},
        {"\\)", only(U')')},
        {"\\{", only(U'{')},
        {"\\|", only(U'|')},
        {"\\*", only(U'*')},
        {"\\?", only(U'?')},
        {"\\\\", only(U'\\')},
        {"\\[", only(U'[')},
        {"\\]", only(U']')},
        {"\\n", only(U'\n')},
        {"\\t", only(U'\t')},
        {"[a\\[]", [](char32_t c) { return c == U'a' || c == U'['; }},
        {"[\\]\\\\]", [](char32_t c) { return c == U']' || c == U'\\'; }},
        {"[\\n\\t]", [](char32_t c) { return c == U'\n' || c == U'\t'; }}};
    return table;
  }

  // The property escapes.  The RE2 engine reads them; the std_regex engine
  // refuses them (a test above checks this), so only RE2 patterns have them.
  const std::vector<set_choice>&
  property_choices() {
    static const std::vector<set_choice> table = {
        {"\\p{Nd}", [](char32_t c) { return is_decimal_digit(c); }},
        {"\\P{Nd}", [](char32_t c) { return !is_decimal_digit(c); }},
        {"\\p{L}", [](char32_t c) { return is_letter(c); }},
        {"\\P{L}", [](char32_t c) { return !is_letter(c); }},
        {"\\p{S}", [](char32_t c) { return is_symbol(c); }},
        {"\\P{S}", [](char32_t c) { return !is_symbol(c); }},
        {"[\\p{L}_]", [](char32_t c) { return is_letter(c) || c == U'_'; }},
        {"[^\\p{Nd}]", [](char32_t c) { return !is_decimal_digit(c); }}};
    return table;
  }

  const std::vector<set_choice>&
  class_choices() {
    static const std::vector<set_choice> table = {
        {"[a-b]", [](char32_t c) { return c == U'a' || c == U'b'; }},
        {"[^a]", [](char32_t c) { return c != U'a'; }},
        {"[ac1]",
         [](char32_t c) { return c == U'a' || c == U'c' || c == U'1'; }},
        {"[^a-c1]",
         [](char32_t c) {
           return !(c == U'a' || c == U'b' || c == U'c' || c == U'1');
         }},
        {"\\d", [](char32_t c) { return is_decimal_digit(c); }},
        {"\\D", [](char32_t c) { return !is_decimal_digit(c); }},
        {"\\w", [](char32_t c) { return is_word_char(c); }},
        {"\\W", [](char32_t c) { return !is_word_char(c); }},
        {"\\i", [](char32_t c) { return is_name_start(c); }},
        {"\\I", [](char32_t c) { return !is_name_start(c); }},
        {"\\c", [](char32_t c) { return is_name_char(c); }},
        {"\\C", [](char32_t c) { return !is_name_char(c); }},
        {"[\\i\\d]",
         [](char32_t c) { return is_name_start(c) || is_decimal_digit(c); }},
        {"[^\\w]", [](char32_t c) { return !is_word_char(c); }},
        {"\\s", [](char32_t c) { return is_xsd_space(c); }},
        {"\\S", [](char32_t c) { return !is_xsd_space(c); }},
        {"[a\\s]", [](char32_t c) { return c == U'a' || is_xsd_space(c); }},
        {"[^\\s]", [](char32_t c) { return !is_xsd_space(c); }},
        {"[a\\W]", [](char32_t c) { return c == U'a' || !is_word_char(c); }},
        {"[\\w-]", [](char32_t c) { return is_word_char(c) || c == U'-'; }},
        {"\\.", [](char32_t c) { return c == U'.'; }},
        {"\\-", [](char32_t c) { return c == U'-'; }},
        {".", [](char32_t c) { return c != U'\n' && c != U'\r'; }}};
    return table;
  }

  re_ptr
  make_node(re_node node) {
    return std::make_shared<const re_node>(std::move(node));
  }

  re_ptr
  make_literal(char32_t c) {
    re_node n;
    n.kind = re_kind::literal;
    n.letter = c;
    return make_node(std::move(n));
  }

  // The expression that matches the empty text: "" in an alternation, and
  // "()" elsewhere.
  re_ptr
  make_empty() {
    re_node n;
    n.kind = re_kind::empty;
    return make_node(std::move(n));
  }

  re_ptr
  make_set(const set_choice& choice) {
    re_node n;
    n.kind = re_kind::set;
    n.source = choice.source;
    n.accepts = choice.accepts;
    return make_node(std::move(n));
  }

  re_ptr
  make_operator(re_kind kind, std::vector<re_ptr> parts, int low = 0,
                int high = 0) {
    re_node n;
    n.kind = kind;
    n.parts = std::move(parts);
    n.low = low;
    n.high = high;
    return make_node(std::move(n));
  }

  // A number in [low, high) with the same chance for each number.  (The
  // generator rc::gen::inRange takes the numbers near low while the size of
  // the test is small, so the expressions would be mostly one character.)
  rc::Gen<int>
  gen_between(int low, int high) {
    return rc::gen::resize(100, rc::gen::inRange(low, high));
  }

  // An element of the container with the same chance for each element.
  template <typename Container>
  rc::Gen<typename Container::value_type>
  gen_pick(Container elements) {
    return rc::gen::resize(100, rc::gen::elementOf(std::move(elements)));
  }

  // A part that has no operand: a character (for RE2, also a character with
  // two, three or four bytes), a set, or the empty expression.
  rc::Gen<re_ptr>
  gen_leaf(xb::validation_engine engine) {
    return rc::gen::exec([engine]() -> re_ptr {
      const bool re2 = engine == xb::validation_engine::re2;
      const int choice = *gen_between(0, 12);
      if (choice <= 2) {
        // The characters ^ and $ are ordinary characters in XSD.
        return make_literal(*gen_pick(std::u32string(U"abc1$^")));
      } else if (choice == 3 && re2) {
        return make_literal(*gen_pick(std::u32string(U"é٣͸€\U0001F600")));
      } else if (choice <= 5) {
        return make_set(*gen_pick(class_choices()));
      } else if (choice <= 7) {
        return make_set(*gen_pick(escape_choices()));
      } else if (choice <= 9 && re2) {
        return make_set(*gen_pick(property_choices()));
      } else if (choice <= 9) {
        return make_set(*gen_pick(escape_choices()));
      } else {
        return make_empty();
      }
    });
  }

  rc::Gen<re_ptr>
  gen_re(int depth, xb::validation_engine engine) {
    return rc::gen::exec([depth, engine]() -> re_ptr {
      const int choice = *gen_between(0, depth <= 0 ? 1 : 10);
      switch (choice) {
        case 0:
        case 1:
          return *gen_leaf(engine);
        case 2:
        case 3: {
          const int count = *gen_between(2, 4);
          std::vector<re_ptr> parts;
          for (int i = 0; i < count; ++i)
            parts.push_back(*gen_re(depth - 1, engine));
          return make_operator(choice == 2 ? re_kind::concat
                                           : re_kind::alternation,
                               std::move(parts));
        }
        case 4:
          return make_operator(re_kind::optional, {*gen_re(depth - 1, engine)});
        case 5:
          return make_operator(re_kind::star, {*gen_re(depth - 1, engine)});
        case 6:
          return make_operator(re_kind::plus, {*gen_re(depth - 1, engine)});
        case 7:
          return make_operator(re_kind::concat, {*gen_re(depth - 1, engine),
                                                 *gen_re(depth - 1, engine)});
        default: {
          const int low = *gen_between(0, 3);
          const int high =
              *rc::gen::oneOf(rc::gen::just(-1), gen_between(low, low + 3));
          return make_operator(re_kind::repeat, {*gen_re(depth - 1, engine)},
                               low, high);
        }
      }
    });
  }

  // -- The text of the pattern

  std::string
  render_pattern(const re_node& n, bool top);

  std::string
  render_operand(const re_node& n) {
    if (n.kind == re_kind::literal || n.kind == re_kind::set) {
      return render_pattern(n, false);
    } else {
      return "(" + render_pattern(n, true) + ")";
    }
  }

  std::string
  render_quantifier(const re_node& n) {
    switch (n.kind) {
      case re_kind::optional:
        return "?";
      case re_kind::star:
        return "*";
      case re_kind::plus:
        return "+";
      default:
        if (n.high < 0) return "{" + std::to_string(n.low) + ",}";
        if (n.high == n.low) return "{" + std::to_string(n.low) + "}";
        return "{" + std::to_string(n.low) + "," + std::to_string(n.high) + "}";
    }
  }

  std::string
  render_pattern(const re_node& n, bool top) {
    switch (n.kind) {
      case re_kind::empty:
        return top ? "" : "()";
      case re_kind::literal:
        return to_utf8(std::u32string(1, n.letter));
      case re_kind::set:
        return n.source;
      case re_kind::concat: {
        std::string out;
        for (const auto& part : n.parts)
          out += render_pattern(*part, false);
        return out;
      }
      case re_kind::alternation: {
        // The first branch has no bar before it, also when it is empty.
        std::string out;
        for (std::size_t i = 0; i < n.parts.size(); ++i)
          out += (i == 0 ? "" : "|") + render_pattern(*n.parts[i], true);
        return top ? out : "(" + out + ")";
      }
      default:
        return render_operand(*n.parts.front()) + render_quantifier(n);
    }
  }

  // -- The reference matcher: the positions where a match can end

  using positions = std::set<std::size_t>;

  positions
  ends_of(const re_node& n, const std::u32string& text, std::size_t from);

  positions
  step_all(const re_node& n, const std::u32string& text,
           const positions& from) {
    positions out;
    for (auto p : from) {
      const auto ends = ends_of(n, text, p);
      out.insert(ends.begin(), ends.end());
    }
    return out;
  }

  // The positions after zero or more matches of n.
  positions
  closure(const re_node& n, const std::u32string& text, positions start) {
    positions all = start;
    positions frontier = start;
    while (!frontier.empty()) {
      positions fresh;
      for (auto p : step_all(n, text, frontier)) {
        if (all.insert(p).second) fresh.insert(p);
      }
      frontier = std::move(fresh);
    }
    return all;
  }

  positions
  ends_of_repeat(const re_node& n, const std::u32string& text,
                 std::size_t from) {
    positions current{from};
    for (int i = 0; i < n.low; ++i)
      current = step_all(*n.parts.front(), text, current);
    if (n.high < 0) {
      return closure(*n.parts.front(), text, current);
    } else {
      positions all = current;
      for (int i = n.low; i < n.high; ++i) {
        current = step_all(*n.parts.front(), text, current);
        all.insert(current.begin(), current.end());
      }
      return all;
    }
  }

  positions
  ends_of(const re_node& n, const std::u32string& text, std::size_t from) {
    switch (n.kind) {
      case re_kind::empty:
        return positions{from};
      case re_kind::literal:
        return from < text.size() && text[from] == n.letter
                   ? positions{from + 1}
                   : positions{};
      case re_kind::set:
        return from < text.size() && n.accepts(text[from]) ? positions{from + 1}
                                                           : positions{};
      case re_kind::concat: {
        positions current{from};
        for (const auto& part : n.parts)
          current = step_all(*part, text, current);
        return current;
      }
      case re_kind::alternation: {
        positions all;
        for (const auto& part : n.parts) {
          const auto ends = ends_of(*part, text, from);
          all.insert(ends.begin(), ends.end());
        }
        return all;
      }
      case re_kind::optional: {
        auto all = ends_of(*n.parts.front(), text, from);
        all.insert(from);
        return all;
      }
      case re_kind::star:
        return closure(*n.parts.front(), text, {from});
      case re_kind::plus:
        return closure(*n.parts.front(), text,
                       ends_of(*n.parts.front(), text, from));
      default:
        return ends_of_repeat(n, text, from);
    }
  }

  bool
  reference_matches(const re_node& n, const std::u32string& text) {
    return ends_of(n, text, 0).count(text.size()) == 1;
  }

  // -- Texts: from the language, near the language, and random

  struct choices {
    std::vector<unsigned> picks;
    std::size_t at = 0;

    // A number below bound.
    unsigned
    next(unsigned bound) {
      const unsigned pick = picks.empty() ? 0 : picks[at++ % picks.size()];
      return pick % bound;
    }
  };

  std::u32string
  sample(const re_node& n, choices& random, const std::u32string& alphabet) {
    switch (n.kind) {
      case re_kind::empty:
        return std::u32string();
      case re_kind::literal:
        return std::u32string(1, n.letter);
      case re_kind::set: {
        std::u32string allowed;
        for (char32_t c : alphabet)
          if (n.accepts(c)) allowed += c;
        return allowed.empty()
                   ? std::u32string()
                   : std::u32string(
                         1, allowed[random.next(
                                static_cast<unsigned>(allowed.size()))]);
      }
      case re_kind::concat: {
        std::u32string out;
        for (const auto& part : n.parts)
          out += sample(*part, random, alphabet);
        return out;
      }
      case re_kind::alternation:
        return sample(
            *n.parts[random.next(static_cast<unsigned>(n.parts.size()))],
            random, alphabet);
      default: {
        unsigned count = 0;
        switch (n.kind) {
          case re_kind::optional:
            count = random.next(2);
            break;
          case re_kind::star:
            count = random.next(4);
            break;
          case re_kind::plus:
            count = 1 + random.next(3);
            break;
          default:
            count = static_cast<unsigned>(n.low) +
                    random.next(
                        n.high < 0 ? 3u
                                   : static_cast<unsigned>(n.high - n.low + 1));
            break;
        }
        std::u32string out;
        for (unsigned i = 0; i < count; ++i)
          out += sample(*n.parts.front(), random, alphabet);
        return out;
      }
    }
  }

  std::u32string
  edit(std::u32string text, unsigned how, unsigned where, char32_t letter) {
    if (text.empty()) return std::u32string(1, letter);
    where %= static_cast<unsigned>(text.size());
    switch (how % 3) {
      case 0:
        text.erase(where, 1);
        break;
      case 1:
        text.insert(where, 1, letter);
        break;
      default:
        text[where] = letter;
        break;
    }
    return text;
  }

  enum class text_origin { random, sampled_member, edited_member };

  struct pattern_text {
    std::u32string text;
    text_origin origin;
  };

  // The origin of a text: 1 in 6 is random, 3 in 6 are a member of the
  // language, 2 in 6 are a member with one edit.
  text_origin
  origin_of(int how) {
    if (how == 0) {
      return text_origin::random;
    } else if (how <= 3) {
      return text_origin::sampled_member;
    } else {
      return text_origin::edited_member;
    }
  }

  rc::Gen<pattern_text>
  gen_pattern_text(const re_ptr& re, const std::u32string& alphabet) {
    return rc::gen::exec([re, &alphabet]() -> pattern_text {
      choices random;
      random.picks = *rc::gen::container<std::vector<unsigned>>(
          rc::gen::arbitrary<unsigned>());
      const int how = *gen_between(0, 6);
      const auto letter = *rc::gen::elementOf(alphabet);
      const auto where = *rc::gen::arbitrary<unsigned>();
      const auto kind_of_edit = *rc::gen::arbitrary<unsigned>();
      const auto origin = origin_of(how);
      if (origin == text_origin::random) {
        return {
            *rc::gen::container<std::u32string>(rc::gen::elementOf(alphabet)),
            origin};
      } else {
        const auto member = sample(*re, random, alphabet);
        return {origin == text_origin::sampled_member
                    ? member
                    : edit(member, kind_of_edit, where, letter),
                origin};
      }
    });
  }

  bool
  contains_any(const std::string& pattern,
               std::initializer_list<const char*> parts) {
    return std::any_of(parts.begin(), parts.end(), [&](const char* part) {
      return pattern.find(part) != std::string::npos;
    });
  }

  // The report of the rates: which kinds of pattern and text the generators
  // build.
  void
  classify_pattern_case(const std::string& pattern,
                        const std::u32string& text) {
    RC_CLASSIFY(contains_any(pattern, {"\\(", "\\)", "\\{", "\\|", "\\*", "\\?",
                                       "\\\\", "\\[", "\\]"}),
                "an escaped metacharacter");
    RC_CLASSIFY(contains_any(pattern, {"\\n", "\\t"}), "an escape \\n or \\t");
    RC_CLASSIFY(contains_any(pattern, {"\\p{", "\\P{"}), "a property escape");
    RC_CLASSIFY(contains_any(pattern, {"|)", "(|", "||", "()"}) ||
                    pattern.starts_with("|") || pattern.ends_with("|"),
                "an empty branch or group");
    RC_CLASSIFY(std::any_of(text.begin(), text.end(),
                            [](char32_t c) { return c >= 0x800; }),
                "a text with a 3-byte or 4-byte code point");
    RC_CLASSIFY(text.empty(), "an empty text");
  }

  // The checker of the pattern and the reference give the same verdict.
  void
  check_pattern_against_reference(xb::validation_engine engine,
                                  std::size_t& members,
                                  std::size_t& non_members) {
    // std::regex backtracks.  Its time grows exponentially with the text
    // for nested repetition such as "(.*)*", and with the depth for nested
    // repetition of a part that can be empty: "((1*)+)+" does not finish on
    // a text of 9 characters.  The law holds for every expression and text,
    // but this engine can check only shallow expressions and short texts in
    // a test.  RE2 runs in linear time and gets the full generator.
    const bool backtracks = engine == xb::validation_engine::std_regex;
    const auto re = *gen_re(backtracks ? 2 : 3, engine);
    constexpr std::size_t longest_std_regex_text = 12;
    const auto generated = *gen_pattern_text(re, alphabet_of(engine));
    auto text = generated.text;
    RC_CLASSIFY(generated.origin == text_origin::random, "text is random");
    RC_CLASSIFY(generated.origin == text_origin::sampled_member,
                "text is a sampled member");
    RC_CLASSIFY(generated.origin == text_origin::edited_member,
                "text is an edit of a member");
    if (backtracks) text.resize(std::min(text.size(), longest_std_regex_text));
    facet_set f;
    f.patterns = {render_pattern(*re, true)};
    simple_type_options options;
    options.pattern_engine = engine;
    const auto utf8 = to_utf8(text);
    RC_LOG() << "pattern [" << f.patterns.front() << "] text [" << utf8
             << "]\n";
    const bool expected = reference_matches(*re, text);
    classify_pattern_case(f.patterns.front(), text);
    RC_CLASSIFY(expected, "member");
    (expected ? members : non_members)++;
    const auto checker =
        compile_in({restriction("r", xs("string"), f)}, "r", options);
    RC_ASSERT(ok(checker, utf8) == expected);
  }

} // namespace

TEST_CASE("simple_type_checker law: a pattern accepts exactly the language of "
          "its expression (std_regex, expressions of depth at most 2, texts "
          "of at most 12 characters)",
          "[validation][simple_type][property]") {
  std::size_t members = 0;
  std::size_t non_members = 0;
  CHECK(rc::check([&] {
    check_pattern_against_reference(xb::validation_engine::std_regex, members,
                                    non_members);
  }));
  // At least one text in ten is a member, and at least one in ten is not, so
  // the law does not hold by rejecting everything or by accepting everything.
  CHECK(members * 10 > members + non_members);
  CHECK(non_members * 10 > members + non_members);
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker law: a pattern accepts exactly the language of "
          "its expression (RE2), so the two engines agree",
          "[validation][simple_type][property]") {
  std::size_t members = 0;
  std::size_t non_members = 0;
  CHECK(rc::check([&] {
    check_pattern_against_reference(xb::validation_engine::re2, members,
                                    non_members);
  }));
  CHECK(members * 10 > members + non_members);
  CHECK(non_members * 10 > members + non_members);
}
#endif

// -- Law: a class subtraction is refused wherever it stands
//
// XSD reads "[a-z-[aeiou]]" as a subtraction.  The engines read it in another
// way, so the checker refuses each pattern that has a subtraction, with any
// expression before and after it, for each engine.

namespace {

  const std::vector<std::string>&
  subtraction_classes() {
    static const std::vector<std::string> table = {"[a-z-[aeiou]]",
                                                   "[a-d-[bc]]", "[\\d-[5]]",
                                                   "[^a-c-[b]]", "[\\w-[\\d]]"};
    return table;
  }

  bool
  is_leaf(const re_node& n) {
    return n.parts.empty();
  }

  std::size_t
  leaf_count(const re_node& n) {
    return is_leaf(n)
               ? 1
               : std::accumulate(n.parts.begin(), n.parts.end(), std::size_t{0},
                                 [](std::size_t sum, const re_ptr& part) {
                                   return sum + leaf_count(*part);
                                 });
  }

  // The expression with the leaf at the place (in the order of the text)
  // replaced.  The place counts down while the function visits the leaves.
  re_ptr
  replace_leaf(const re_ptr& n, long& place, const re_ptr& replacement) {
    if (is_leaf(*n)) {
      return place-- == 0 ? replacement : n;
    } else {
      re_node copy = *n;
      for (auto& part : copy.parts) {
        part = replace_leaf(part, place, replacement);
      }
      return make_node(std::move(copy));
    }
  }

  re_ptr
  make_class(const std::string& source) {
    re_node n;
    n.kind = re_kind::set;
    n.source = source;
    n.accepts = [](char32_t) { return false; };
    return make_node(std::move(n));
  }

  // The pattern text of an expression with the class at a random leaf.  The
  // leaf can stand in a branch, in a group, under a quantifier, and at the
  // start or at the end of the pattern.
  std::string
  pattern_with_class_at_random_leaf(const re_ptr& context,
                                    const std::string& source,
                                    std::size_t leaf) {
    long place = static_cast<long>(leaf);
    return render_pattern(*replace_leaf(context, place, make_class(source)),
                          true);
  }

  void
  check_subtraction_is_refused(xb::validation_engine engine) {
    const auto context = *gen_re(2, engine);
    const auto leaf = static_cast<std::size_t>(
        *gen_between(0, static_cast<int>(leaf_count(*context))));
    const auto subtraction = *gen_pick(subtraction_classes());
    const auto pattern =
        pattern_with_class_at_random_leaf(context, subtraction, leaf);
    // The same pattern with a plain class is valid, so the refusal comes from
    // the subtraction and not from another defect of the pattern.
    const auto control =
        pattern_with_class_at_random_leaf(context, "[a-z]", leaf);
    RC_LOG() << "pattern [" << pattern << "] control [" << control << "]\n";
    const std::string quantifier_marks = "*+?{";
    RC_CLASSIFY(pattern.find('|') != std::string::npos, "has a branch");
    RC_CLASSIFY(std::any_of(quantifier_marks.begin(), quantifier_marks.end(),
                            [&](char mark) {
                              return pattern.find(subtraction + mark) !=
                                     std::string::npos;
                            }),
                "the subtraction has a quantifier");
    RC_CLASSIFY(pattern.starts_with(subtraction),
                "starts with the subtraction");
    RC_CLASSIFY(pattern.ends_with(subtraction), "ends with the subtraction");
    RC_CLASSIFY(pattern.find("(" + subtraction) != std::string::npos,
                "the subtraction opens a group");
    simple_type_options options;
    options.pattern_engine = engine;
    facet_set control_facets;
    control_facets.patterns = {control};
    const bool control_compiles = [&] {
      try {
        compile_in({restriction("r", xs("string"), control_facets)}, "r",
                   options);
        return true;
      } catch (const std::exception&) { return false; }
    }();
    RC_ASSERT(control_compiles);
    facet_set f;
    f.patterns = {pattern};
    RC_ASSERT_THROWS_AS(
        compile_in({restriction("r", xs("string"), f)}, "r", options),
        std::invalid_argument);
  }

} // namespace

TEST_CASE("simple_type_checker law: a class subtraction is refused wherever "
          "it stands (std_regex)",
          "[validation][simple_type][property]") {
  CHECK(rc::check(
      [] { check_subtraction_is_refused(xb::validation_engine::std_regex); }));
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker law: a class subtraction is refused wherever "
          "it stands (RE2)",
          "[validation][simple_type][property]") {
  CHECK(rc::check(
      [] { check_subtraction_is_refused(xb::validation_engine::re2); }));
}
#endif

// -- Laws: the XSD classes over all code points (RE2)
//
//   - For each class letter pair (\i \I, \c \C, \d \D, \w \W), exactly one of
//     the two matches a code point that is not a surrogate.
//   - A name-start character is a name character: \i implies \c.
//   - \i and \c match exactly the code points of the XML 1.0 (fifth edition)
//     productions NameStartChar (with the colon) and NameChar.  The lists
//     below are written apart from the tables of the translation.

namespace {

  struct inclusive_range {
    char32_t low;
    char32_t high;
  };

  bool
  in_any(char32_t c, std::initializer_list<inclusive_range> ranges) {
    return std::any_of(ranges.begin(), ranges.end(), [c](inclusive_range r) {
      return r.low <= c && c <= r.high;
    });
  }

  // The production NameStartChar of XML 1.0, with the colon.
  bool
  xml_name_start(char32_t c) {
    return in_any(c, {{U':', U':'},
                      {U'A', U'Z'},
                      {U'_', U'_'},
                      {U'a', U'z'},
                      {0xC0, 0xD6},
                      {0xD8, 0xF6},
                      {0xF8, 0x2FF},
                      {0x370, 0x37D},
                      {0x37F, 0x1FFF},
                      {0x200C, 0x200D},
                      {0x2070, 0x218F},
                      {0x2C00, 0x2FEF},
                      {0x3001, 0xD7FF},
                      {0xF900, 0xFDCF},
                      {0xFDF0, 0xFFFD},
                      {0x10000, 0xEFFFF}});
  }

  // The production NameChar of XML 1.0.
  bool
  xml_name_char(char32_t c) {
    return xml_name_start(c) || in_any(c, {{U'-', U'-'},
                                           {U'.', U'.'},
                                           {U'0', U'9'},
                                           {0xB7, 0xB7},
                                           {0x300, 0x36F},
                                           {0x203F, 0x2040}});
  }

  std::string
  encode_utf8(char32_t c) {
    std::string out;
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
  }

  bool
  is_surrogate(char32_t c) {
    return c >= 0xD800 && c <= 0xDFFF;
  }

#ifdef XB_HAS_RE2
  // One checker for each class escape, compiled by the RE2 engine.
  struct class_checkers {
    std::map<char, simple_type_checker> by_letter;

    class_checkers() {
      simple_type_options re2;
      re2.pattern_engine = xb::validation_engine::re2;
      for (const char letter : std::string("iIcCdDwW")) {
        facet_set f;
        f.patterns = {std::string("\\") + letter};
        by_letter.emplace(
            letter, compile_in({restriction("r", xs("string"), f)}, "r", re2));
      }
    }

    bool
    matches(char letter, char32_t c) const {
      return ok(by_letter.at(letter), encode_utf8(c));
    }
  };

  // The laws for one code point.
  bool
  complements_differ(const class_checkers& checkers, char32_t c) {
    const std::string lowers = "icdw";
    return std::ranges::all_of(lowers, [&](char lower) {
      const char upper = static_cast<char>(lower - 'a' + 'A');
      return checkers.matches(lower, c) != checkers.matches(upper, c);
    });
  }

  bool
  class_laws_hold(const class_checkers& checkers, char32_t c) {
    return complements_differ(checkers, c) &&
           checkers.matches('i', c) == xml_name_start(c) &&
           checkers.matches('c', c) == xml_name_char(c) &&
           (!checkers.matches('i', c) || checkers.matches('c', c));
  }
#endif

  // The edges of the ranges of the productions, and the code points next to
  // them.
  std::vector<char32_t>
  range_edges() {
    const std::vector<char32_t> edges = {
        0x0,     0x2C,   0x2D,   0x2E,   0x2F,   0x30,    0x39,    0x3A,
        0x3B,    0x40,   0x41,   0x5A,   0x5B,   0x5E,    0x5F,    0x60,
        0x61,    0x7A,   0x7B,   0x7F,   0xB6,   0xB7,    0xB8,    0xBF,
        0xC0,    0xD6,   0xD7,   0xD8,   0xF6,   0xF7,    0xF8,    0x2FF,
        0x300,   0x36F,  0x370,  0x37D,  0x37E,  0x37F,   0x1FFF,  0x2000,
        0x200B,  0x200C, 0x200D, 0x200E, 0x203E, 0x203F,  0x2040,  0x2041,
        0x206F,  0x2070, 0x218F, 0x2190, 0x2BFF, 0x2C00,  0x2FEF,  0x2FF0,
        0x3000,  0x3001, 0xD7FF, 0xE000, 0xF8FF, 0xF900,  0xFDCF,  0xFDD0,
        0xFDEF,  0xFDF0, 0xFFFD, 0xFFFE, 0xFFFF, 0x10000, 0xEFFFF, 0xF0000,
        0x10FFFF};
    return edges;
  }

} // namespace

// -- Laws: is_ncname over code points
//
//   - For a code point c that is not a surrogate, is_ncname(utf8(c)) holds
//     exactly when c is a NameStartChar of XML 1.0 (fifth edition) and not
//     the colon.
//   - is_ncname("a" + utf8(c)) holds exactly when c is a NameChar and not
//     the colon.
//   - A text with a colon, the empty text, and a text that is not valid
//     UTF-8 are not an NCName.
//   The reference is xml_name_start() and xml_name_char() above, which are
//   written apart from the library.

namespace {

  bool
  ncname_start_reference(char32_t c) {
    return xml_name_start(c) && c != U':';
  }

  bool
  ncname_char_reference(char32_t c) {
    return xml_name_char(c) && c != U':';
  }

  bool
  ncname_laws_hold(char32_t c) {
    return xb::is_ncname(encode_utf8(c)) == ncname_start_reference(c) &&
           xb::is_ncname("a" + encode_utf8(c)) == ncname_char_reference(c);
  }

  // Texts that are not valid UTF-8, each with a lead of an ASCII name.
  std::vector<std::string>
  invalid_utf8_texts() {
    return {"a\x80",         "a\xC0\x80",        "a\xC1\xBF", "a\xE0\x80\x80",
            "a\xED\xA0\x80", "a\xF5\x80",        "a\xC3",     "a\xE2\x82",
            "\xFF",          "a\xF4\x90\x80\x80"};
  }

} // namespace

TEST_CASE("is_ncname law: the edges of the ranges of XML 1.0 agree with the "
          "reference",
          "[validation][simple_type][ncname]") {
  for (const char32_t edge : range_edges()) {
    INFO("code point U+" << std::hex << static_cast<unsigned>(edge));
    if (!is_surrogate(edge)) { CHECK(ncname_laws_hold(edge)); }
  }
}

TEST_CASE("is_ncname law: each code point agrees with the reference",
          "[validation][simple_type][ncname][property]") {
  CHECK(rc::check([] {
    const auto near_edge = *rc::gen::arbitrary<bool>();
    const auto edges = range_edges();
    const auto c = static_cast<char32_t>(*rc::gen::suchThat(
        near_edge ? rc::gen::map(rc::gen::elementOf(edges),
                                 [](char32_t e) { return static_cast<int>(e); })
                  : rc::gen::inRange(0, 0x110000),
        [](int v) { return !is_surrogate(static_cast<char32_t>(v)); }));
    RC_CLASSIFY(near_edge, "an edge of a range");
    RC_CLASSIFY(!near_edge, "a random code point");
    RC_CLASSIFY(ncname_start_reference(c), "a start character");
    RC_CLASSIFY(!ncname_start_reference(c) && ncname_char_reference(c),
                "a name character that cannot start a name");
    RC_CLASSIFY(!ncname_char_reference(c), "not a name character");
    RC_ASSERT(ncname_laws_hold(c));
  }));
}

TEST_CASE("is_ncname law: the colon, the empty text and invalid UTF-8 are "
          "refused",
          "[validation][simple_type][ncname][property]") {
  CHECK(rc::check([] {
    const auto good = *rc::gen::element<std::string>("a", "_x",
                                                     "gr\xC3\xB6\xC3\x9F"
                                                     "e");
    const auto where = *rc::gen::inRange<std::size_t>(0, good.size() + 1);
    const auto with_colon = good.substr(0, where) + ":" + good.substr(where);
    RC_CLASSIFY(where == 0, "the colon is first");
    RC_CLASSIFY(where == good.size(), "the colon is last");
    RC_ASSERT(xb::is_ncname(good));
    RC_ASSERT(!xb::is_ncname(with_colon));
  }));
  CHECK_FALSE(xb::is_ncname(""));
  for (const auto& text : invalid_utf8_texts()) {
    INFO("text of " << text.size() << " bytes");
    CHECK_FALSE(xb::is_ncname(text));
  }
}

namespace {

  // The overlong UTF-8 form of `c` with `bytes` bytes.  An overlong form uses
  // more bytes than the shortest form; UTF-8 forbids it.
  std::string
  overlong_utf8(char32_t c, int bytes) {
    std::string out;
    if (bytes == 2) {
      out += static_cast<char>(0xC0 | (c >> 6));
    } else if (bytes == 3) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
    }
    out += static_cast<char>(0x80 | (c & 0x3F));
    return out;
  }

} // namespace

TEST_CASE("decode_utf8: an overlong form and a code point above U+10FFFF are "
          "not valid",
          "[validation][simple_type][ncname]") {
  // Each of these decodes to a name character when the decoder checks only
  // the lead byte and the continuation bytes.
  for (const std::string text : {"a\xE0\x81\x81", "\xE0\x9F\xBF",
                                 "a\xF0\x80\x81\x81", "\xF0\x8F\xBF\xBF"}) {
    INFO("text of " << text.size() << " bytes");
    CHECK_FALSE(xb::is_ncname(text));
  }
  const std::string above = "\xF4\x90\x80\x80";
  CHECK(xb::decode_utf8(above, 0).code_point == xb::invalid_code_point);
  // ED A0 80 is the form of the surrogate U+D800, which UTF-8 does not allow.
  const std::string surrogate = "\xED\xA0\x80";
  CHECK(xb::decode_utf8(surrogate, 0).code_point == xb::invalid_code_point);
  const std::string last_before_surrogates = "\xED\x9F\xBF";
  CHECK(xb::decode_utf8(last_before_surrogates, 0).code_point == 0xD7FF);
  const std::string overlong_a = "\xE0\x81\x81";
  CHECK(xb::decode_utf8(overlong_a, 0).code_point == xb::invalid_code_point);
  // The shortest forms at the edges stay valid.
  const std::string first_three = "\xE0\xA0\x80";
  CHECK(xb::decode_utf8(first_three, 0).code_point == 0x800);
  const std::string first_four = "\xF0\x90\x80\x80";
  CHECK(xb::decode_utf8(first_four, 0).code_point == 0x10000);
  const std::string last = "\xF4\x8F\xBF\xBF";
  CHECK(xb::decode_utf8(last, 0).code_point == 0x10FFFF);
}

TEST_CASE("is_ncname law: an overlong form of a name character is refused",
          "[validation][simple_type][ncname][property]") {
  // Only name characters below U+10000: their shortest form is accepted, so
  // a decoder that accepts an overlong form makes the law fail.
  std::vector<char32_t> name_characters;
  for (const char32_t edge : range_edges())
    if (edge < 0x10000 && !is_surrogate(edge) && ncname_char_reference(edge))
      name_characters.push_back(edge);
  REQUIRE_FALSE(name_characters.empty());
  CHECK(rc::check([&] {
    const char32_t c = *rc::gen::elementOf(name_characters);
    // A code point below U+0080 has overlong forms of 2, 3 and 4 bytes, one
    // below U+0800 of 3 and 4 bytes, and one below U+10000 of 4 bytes.
    const int shortest = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
    const int bytes = *rc::gen::inRange(shortest + 1, 5);
    RC_CLASSIFY(bytes == 2, "2 bytes");
    RC_CLASSIFY(bytes == 3, "3 bytes");
    RC_CLASSIFY(bytes == 4, "4 bytes");
    const auto text = "a" + overlong_utf8(c, bytes);
    RC_ASSERT(!xb::is_ncname(text));
  }));
}

TEST_CASE("xml name ranges: both tables hold the colon, and each name start "
          "character is a name character",
          "[validation][simple_type][ncname]") {
  using xb::xml_name_ranges::in_ranges;
  using xb::xml_name_ranges::name_char_ranges;
  using xb::xml_name_ranges::name_start_ranges;
  CHECK(in_ranges(name_start_ranges, U':'));
  CHECK(in_ranges(name_char_ranges, U':'));
  for (const auto& range : name_start_ranges) {
    INFO("range U+" << std::hex << static_cast<unsigned>(range.low));
    CHECK(in_ranges(name_char_ranges, range.low));
    CHECK(in_ranges(name_char_ranges, range.high));
  }
  // The tables agree with the references of this file at their edges.
  for (const char32_t edge : range_edges()) {
    if (edge != U':' && !is_surrogate(edge)) {
      INFO("code point U+" << std::hex << static_cast<unsigned>(edge));
      CHECK(in_ranges(name_start_ranges, edge) == ncname_start_reference(edge));
      CHECK(in_ranges(name_char_ranges, edge) == ncname_char_reference(edge));
    }
  }
}

// -- Laws: split_qname and is_qname
//
// The reference is the XML Namespaces rule: a QName is an NCName, or two
// NCNames with one colon between them.
//   - split_qname(x) has no value exactly when x is not a QName.
//   - is_qname(x) is true exactly when split_qname(x) has a value.
//   - For "p:l" the prefix is "p" and the local name is "l".  For "l" the
//     prefix has no value and the local name is "l".
//   - A text with two colons, or with an empty part, is not a QName.

TEST_CASE("is_qname law: the split follows the rule of XML Namespaces",
          "[validation][simple_type][qname][property]") {
  CHECK(rc::check([] {
    const auto part =
        rc::gen::element<std::string>("a", "_x", "b-c", "1a", "", "a.b",
                                      "gr\xC3\xB6\xC3\x9F"
                                      "e");
    const auto first = *part;
    const auto second = *part;
    const auto colons = *rc::gen::inRange<std::size_t>(0, 3);
    std::string text = first;
    if (colons >= 1) { text += ":" + second; }
    if (colons == 2) { text += ":" + first; }
    const bool expected = colons == 0 ? xb::is_ncname(first)
                          : colons == 1
                              ? xb::is_ncname(first) && xb::is_ncname(second)
                              : false;
    RC_CLASSIFY(expected, "a QName");
    RC_CLASSIFY(!expected, "not a QName");
    RC_CLASSIFY(colons == 0, "no colon");
    RC_CLASSIFY(colons == 2, "two colons");
    const auto parts = xb::split_qname(text);
    RC_ASSERT(parts.has_value() == expected);
    RC_ASSERT(xb::is_qname(text) == expected);
    if (parts && colons == 0) {
      RC_ASSERT(!parts->prefix.has_value());
      RC_ASSERT(parts->local == first);
    }
    if (parts && colons == 1) {
      RC_ASSERT(parts->prefix.has_value());
      RC_ASSERT(*parts->prefix == first);
      RC_ASSERT(parts->local == second);
    }
  }));
  CHECK_FALSE(xb::is_qname(""));
  CHECK_FALSE(xb::is_qname(":a"));
  CHECK_FALSE(xb::is_qname("a:"));
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker law: the XSD classes agree with the XML 1.0 "
          "productions at the edges of their ranges (RE2)",
          "[validation][simple_type]") {
  const class_checkers checkers;
  for (const char32_t edge : range_edges()) {
    INFO("code point U+" << std::hex << static_cast<unsigned>(edge));
    CHECK(class_laws_hold(checkers, edge));
  }
}

TEST_CASE("simple_type_checker law: the XSD classes agree with the XML 1.0 "
          "productions for each code point (RE2)",
          "[validation][simple_type][property]") {
  const class_checkers checkers;
  CHECK(rc::check([&] {
    const auto c = static_cast<char32_t>(
        *rc::gen::suchThat(rc::gen::inRange(0, 0x110000), [](int v) {
          return !is_surrogate(static_cast<char32_t>(v));
        }));
    RC_LOG() << "code point " << static_cast<unsigned>(c) << "\n";
    RC_ASSERT(class_laws_hold(checkers, c));
  }));
}
#endif

TEST_CASE("simple_type_checker: the default pattern engine is the default "
          "of the library",
          "[validation][simple_type]") {
  CHECK(simple_type_options{}.pattern_engine ==
        xb::validation::default_pattern_engine());
}

#ifdef XB_HAS_RE2
TEST_CASE("simple_type_checker: the default engine checks a pattern with "
          "nested repetition on a long text in linear time",
          "[validation][simple_type]") {
  // std::regex backtracks exponentially on this pattern; a document could
  // use that to stop the validator.
  facet_set f;
  f.patterns = {R"((.*)*c+ca(\d|\d)+)"};
  const auto checker = restricted("string", f);
  std::string text(20'000, 'a');
  CHECK_FALSE(ok(checker, text));
  CHECK(ok(checker, text + "cca1"));
}
#endif

TEST_CASE("simple_type_checker: two durations that differ are not the same "
          "value, even when all four reference dates give the same instant",
          "[validation][simple_type]") {
  // At each of the four reference dates, the instants of the two durations
  // are equal, because the month that the extra month crosses has 31 days.
  const auto c = builtin("duration");
  CHECK_FALSE(c.same_value("-P13M365D", "-P14M334D"));
  CHECK(c.same_value("-P13M365D", "-P13M365D"));
  facet_set f;
  f.min_inclusive = "-P14M334D";
  expect_invalid(restricted("duration", f), {"-P13M365D"});
}

// -- The test for the prefix of a QName value ------------------------------

TEST_CASE("simple_type_checker: the prefix of a QName must pass the test",
          "[validation][simple_type][qname]") {
  const auto qname_type = builtin("QName");
  const xb::validation::prefix_check only_p = [](std::string_view prefix) {
    return prefix == "p";
  };
  CHECK_FALSE(qname_type.check("p:a", only_p).has_value());
  CHECK(qname_type.check("q:a", only_p).has_value());
  CHECK_FALSE(qname_type.check("a", only_p).has_value());
  CHECK(builtin("NOTATION").check("q:a", only_p).has_value());
  CHECK_FALSE(builtin("NOTATION").check("p:a", only_p).has_value());
  // No test: only the form of the value is checked.
  CHECK_FALSE(qname_type.check("q:a").has_value());
  CHECK_FALSE(qname_type.check("q:a", {}).has_value());
  // The test does not change the other types.
  CHECK_FALSE(builtin("string").check("q:a", only_p).has_value());
}

// -- Patterns: the XSD meaning of the characters of a pattern ---------------

namespace {

  simple_type_checker
  pattern_checker(xb::validation_engine engine, const std::string& pattern) {
    facet_set f;
    f.patterns = {pattern};
    simple_type_options options;
    options.pattern_engine = engine;
    return compile_in({restriction("r", xs("string"), f)}, "r", options);
  }

#ifdef XB_HAS_RE2
  const std::string e_acute_text = "\xC3\xA9"; // U+00E9
  const std::string arabic_three = "\xD9\xA3"; // U+0663, a Nd digit
  const std::string arabic_four = "\xD9\xA4";  // U+0664, a Nd digit
#endif

} // namespace

TEST_CASE("pattern: the dot excludes the line feed and the carriage return, "
          "and ^ and $ are literal characters (both engines)",
          "[validation][simple_type][pattern]") {
  std::vector<xb::validation_engine> engines = {
      xb::validation_engine::std_regex};
#ifdef XB_HAS_RE2
  engines.push_back(xb::validation_engine::re2);
#endif
  for (const auto engine : engines) {
    const auto dot = pattern_checker(engine, "a.b");
    expect_valid(dot, {"axb", "a b", "a\tb"});
    expect_invalid(dot, {"a\rb", "a\nb", "ab"});
    const auto dollar = pattern_checker(engine, "a$");
    expect_valid(dollar, {"a$"});
    expect_invalid(dollar, {"a", ""});
    const auto caret = pattern_checker(engine, "^a");
    expect_valid(caret, {"^a"});
    expect_invalid(caret, {"a", ""});
    const auto digits_dollar = pattern_checker(engine, "[0-9]+$");
    expect_valid(digits_dollar, {"12$"});
    expect_invalid(digits_dollar, {"12"});
    // In a class, ^ (not first) and $ are literal and stay so.
    const auto in_class = pattern_checker(engine, "[a^$]+");
    expect_valid(in_class, {"a^$", "$"});
    expect_invalid(in_class, {"b", ""});
    // An escaped character stays escaped.
    expect_valid(pattern_checker(engine, "\\$\\^"), {"$^"});
  }
}

TEST_CASE("pattern: the name classes of the std_regex engine cover ASCII",
          "[validation][simple_type][pattern]") {
  const auto name =
      pattern_checker(xb::validation_engine::std_regex, "\\i\\c*");
  expect_valid(name, {"a", "a:b", "_x.y-1", ":a"});
  expect_invalid(name, {"1a", "", "a b"});
  const auto word = pattern_checker(xb::validation_engine::std_regex, "\\w+");
  expect_valid(word, {"a1", "A", "a+b"});
  expect_invalid(word, {"a_b", "a b", "a-b", ""});
  const auto digit = pattern_checker(xb::validation_engine::std_regex, "\\d+");
  expect_valid(digit, {"12"});
  expect_invalid(digit, {"a"});
  const auto not_digit =
      pattern_checker(xb::validation_engine::std_regex, "[\\D]+");
  expect_valid(not_digit, {"ab"});
  expect_invalid(not_digit, {"a1"});
}

#ifdef XB_HAS_RE2
TEST_CASE("pattern: RE2 reads \\d, \\w, \\i and \\c with their XSD meaning",
          "[validation][simple_type][pattern]") {
  const auto re2 = xb::validation_engine::re2;
  const auto digits = pattern_checker(re2, "\\d+");
  expect_valid(digits, {"12", arabic_three + arabic_four});
  expect_invalid(digits, {"a", "", "1a"});
  const auto not_digit = pattern_checker(re2, "\\D+");
  expect_valid(not_digit, {"ab", e_acute_text});
  expect_invalid(not_digit, {"a1", arabic_three});

  const auto word = pattern_checker(re2, "\\w+");
  expect_valid(word, {"a1", "n" + e_acute_text, arabic_three, "a+b"});
  expect_invalid(word, {"a_b", "a b", "a-b", "a.b", "", "a\nb"});
  const auto not_word = pattern_checker(re2, "\\W");
  expect_valid(not_word, {"_", " ", "-", "\n"});
  expect_invalid(not_word, {"a", e_acute_text, "$"});

  const auto name = pattern_checker(re2, "\\i\\c*");
  expect_valid(name, {"a", "a:b", "_x.y-1", ":a", e_acute_text + "lan",
                      "a" + arabic_three});
  expect_invalid(name, {"1a", "", "a b", "-a",
                        "a\xC2\xA0"
                        "b"});
  const auto not_name_start = pattern_checker(re2, "\\I");
  expect_valid(not_name_start, {"1", " ", "-"});
  expect_invalid(not_name_start, {"a", ":", e_acute_text});
  const auto not_name_char = pattern_checker(re2, "\\C");
  expect_valid(not_name_char, {" ", "$"});
  expect_invalid(not_name_char, {"a", "-", ".", "5", ":"});
}

TEST_CASE("pattern: the XSD classes work inside a character class (RE2)",
          "[validation][simple_type][pattern]") {
  const auto re2 = xb::validation_engine::re2;
  const auto in_class = pattern_checker(re2, "[\\d.]+");
  expect_valid(in_class, {"1.5", arabic_three + "."});
  expect_invalid(in_class, {"a", ""});
  const auto negative = pattern_checker(re2, "[\\I]");
  expect_valid(negative, {"1", "-"});
  expect_invalid(negative, {"a", e_acute_text});
  const auto negated_class = pattern_checker(re2, "[^\\i]");
  expect_valid(negated_class, {"1", " "});
  expect_invalid(negated_class, {"a", e_acute_text, ":"});
  const auto word = pattern_checker(re2, "[\\w-]+");
  expect_valid(word, {"a-b", e_acute_text});
  expect_invalid(word, {"a_b", " "});
  const auto not_word = pattern_checker(re2, "[\\W]");
  expect_valid(not_word, {"_"});
  expect_invalid(not_word, {"a"});
}

TEST_CASE("pattern: Unicode block boundaries and complements",
          "[validation][pattern]") {
  const auto re2 = xb::validation_engine::re2;
  for (auto expr :
       {R"(\p{IsLatin-1Supplement})", R"([\p{IsLatin-1Supplement}])"}) {
    const auto checker = pattern_checker(re2, expr);
    expect_valid(checker, {"\xc2\x80", "ÿ"});
    expect_invalid(checker, {"\x7f", "Ā"});
  }
  for (auto expr :
       {R"(\P{IsLatin-1Supplement})", R"([\P{IsLatin-1Supplement}])"}) {
    const auto checker = pattern_checker(re2, expr);
    expect_invalid(checker, {"\xc2\x80", "ÿ"});
    expect_valid(checker, {"\x7f", "Ā", "😀"});
  }
  CHECK_THROWS_WITH(
      pattern_checker(xb::validation_engine::std_regex, R"(\p{IsBasicLatin})"),
      Catch::Matchers::ContainsSubstring("RE2"));
}

TEST_CASE("pattern: a character-class subtraction and an unknown block are "
          "compile errors with a message (RE2)",
          "[validation][simple_type][pattern]") {
  const auto re2 = xb::validation_engine::re2;
  CHECK_THROWS_AS(pattern_checker(re2, "[a-z-[aeiou]]"),
                  xb::unsupported_schema);
  CHECK_THROWS_AS(pattern_checker(re2, "[\\i-[:]][\\c-[:]]*"),
                  std::invalid_argument);
  CHECK_THROWS_AS(pattern_checker(re2, "\\p{IsBogus}+"), std::invalid_argument);
  CHECK_THROWS_WITH(pattern_checker(re2, "[a-z-[aeiou]]"),
                    Catch::Matchers::ContainsSubstring("subtraction"));
}
#endif

TEST_CASE("uses_class_subtraction: only an unescaped [ inside a class counts",
          "[validation][simple_type][pattern]") {
  using xb::uses_class_subtraction;
  CHECK(uses_class_subtraction("[a-z-[aeiou]]"));
  CHECK(uses_class_subtraction("x[^a-z-[b]]y"));
  CHECK_FALSE(uses_class_subtraction("[a-z]"));
  CHECK_FALSE(uses_class_subtraction("[\\[a]"));
  CHECK_FALSE(uses_class_subtraction("a[b]c[d]"));
  CHECK_FALSE(uses_class_subtraction("\\[a-z-[b]"));
  CHECK_FALSE(uses_class_subtraction(""));
}

// -- A failure of the std::regex matcher gives false -------------------------

namespace {

  // Traits of std::regex that throw the error of a matcher that is too deep
  // for the character '!' of the text.  (libstdc++ does not throw this error
  // by itself while it matches; libc++ does.)
  struct failing_traits : std::regex_traits<char> {
    char
    translate(char c) const {
      if (c == '!') {
        throw std::regex_error(std::regex_constants::error_stack);
      }
      return c;
    }
  };

} // namespace

TEST_CASE("pattern: a std::regex error while matching gives false and no "
          "exception (fail closed)",
          "[validation][simple_type][pattern]") {
  using xb::validation::detail::regex_full_match_or_false;
  const std::basic_regex<char, failing_traits> compiled(
      "a.b", std::regex_constants::ECMAScript | std::regex_constants::collate);
  CHECK(regex_full_match_or_false(compiled, "axb"));
  CHECK_FALSE(regex_full_match_or_false(compiled, "a!b"));
  CHECK_FALSE(regex_full_match_or_false(compiled, "!"));
  // The text that fails is not a member of the language, and the law that a
  // failure gives false holds for each text.
  CHECK_NOTHROW(regex_full_match_or_false(compiled, "!!!!"));
}

// -- anyURI, number caps and durations --------------------------------------

TEST_CASE("simple_type_checker: any string of XML characters is an anyURI",
          "[validation][simple_type][lexical]") {
  expect_builtin("anyURI",
                 {"50%", "%zz", "a%", "%4", "100% sure", "a b", "\xC3\xA9",
                  "http://a/b?c#d", ""},
                 {"a\x01"
                  "b"});
}

TEST_CASE("simple_type_checker: leading zeros do not count against the digit "
          "cap",
          "[validation][simple_type][lexical][security]") {
  const std::string zeros(5000, '0');
  expect_valid(builtin("int"), {zeros + "1", "-" + zeros + "1", zeros});
  expect_valid(builtin("integer"), {zeros + "42"});
  expect_valid(builtin("decimal"), {zeros + "1.5", zeros + ".5", zeros + "1"});
  // The digits after the leading zeros still count.
  expect_invalid(builtin("integer"), {"1" + std::string(5000, '0')});
  // The zeros at the end of a fraction do not change the value, so they do
  // not count.  The zeros between the point and the first digit set the
  // scale, so they count.
  expect_valid(builtin("decimal"),
               {"1." + std::string(5000, '0'), "1.5" + std::string(5000, '0')});
  expect_invalid(builtin("decimal"), {"1" + std::string(5000, '0'),
                                      "0." + std::string(5000, '0') + "1"});
}

TEST_CASE("simple_type_checker: a range facet on a decimal with a huge scale "
          "is refused fast",
          "[validation][simple_type][lexical][security]") {
  facet_set f;
  f.min_inclusive = "0";
  const auto checker = restricted("decimal", f);
  const auto start = std::chrono::steady_clock::now();
  expect_invalid(checker, {"0." + std::string(1'000'000, '0') + "1"});
  CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
}

TEST_CASE("simple_type_checker: leading zeros of a duration number do not "
          "count against its digit cap",
          "[validation][simple_type][lexical][security]") {
  expect_builtin("duration",
                 {"P0000000001Y", "PT0000000000000000005S", "P00000000012M",
                  "P0000000001DT0000000002H"},
                 {"P1234567890Y", "P0000000001.5Y"});
}

// -- Several patterns and the whiteSpace facet -------------------------------
//
// Laws (XSD 1.1 Part 2, 4.3.4.3 and 4.3.6):
//   - The patterns of one step are alternatives.
//   - The patterns of different steps are conjunctive.
//   - A whiteSpace facet can keep or strengthen the whitespace rule of the
//     base type, never weaken it.

namespace {

  // The patterns that the properties use.
  const std::vector<std::string> pattern_pool = {"[a-c]+", "[0-9]*", "x.",
                                                 "(ab)+", "a|b|1"};

  std::vector<std::string>
  chosen(const std::vector<std::size_t>& indexes) {
    std::vector<std::string> out;
    for (const auto i : indexes) {
      out.push_back(pattern_pool[i % pattern_pool.size()]);
    }
    return out;
  }

  simple_type_checker
  with_patterns(const std::vector<std::string>& patterns) {
    facet_set f;
    f.patterns = patterns;
    return restricted("string", f);
  }

  // The reference of the first law: some single pattern accepts the text.
  bool
  any_single_accepts(const std::vector<std::string>& patterns,
                     std::string_view text) {
    return std::any_of(patterns.begin(), patterns.end(), [&](const auto& p) {
      return ok(with_patterns({p}), text);
    });
  }

  rc::Gen<std::string>
  small_text() {
    return rc::gen::container<std::string>(
        rc::gen::elementOf(std::string("abcx19 ")));
  }

} // namespace

TEST_CASE("simple_type_checker: the patterns of one step are alternatives",
          "[validation][simple_type][pattern]") {
  facet_set f;
  f.patterns = {"[a-z]+", "[0-9]+"};
  const auto c = restricted("string", f);
  expect_valid(c, {"abc", "123", "z"});
  expect_invalid(c, {"a1", "A", "", "1a", " "});
}

TEST_CASE("simple_type_checker: the patterns of different steps are "
          "conjunctive",
          "[validation][simple_type][pattern]") {
  facet_set first;
  first.patterns = {"[a-z0-9]+"};
  facet_set second;
  second.patterns = {"[a-z]+", "9+"};
  const auto c = compile_in({restriction("base", xs("string"), first),
                             restriction("r", mine("base"), second)},
                            "r");
  expect_valid(c, {"abc", "999"});
  expect_invalid(c, {"123", "a9", "ab-", ""});
}

TEST_CASE("simple_type_checker: a pattern sees the text after the whitespace "
          "rule",
          "[validation][simple_type][pattern]") {
  facet_set f;
  f.whitespace = xb::whitespace_mode::collapse;
  f.patterns = {"a b", "c"};
  const auto c = restricted("string", f);
  expect_valid(c, {" a   b ", "a b", "\tc\n"});
  expect_invalid(c, {"ab", "a  c"});
}

TEST_CASE("simple_type_checker: a patterns property with the reference",
          "[validation][simple_type][pattern]") {
  CHECK(rc::check(
      "the checker accepts a text exactly when one single pattern accepts it",
      [] {
        const auto indexes =
            *rc::gen::nonEmpty(rc::gen::container<std::vector<std::size_t>>(
                rc::gen::inRange<std::size_t>(0, pattern_pool.size())));
        const auto text = *small_text();
        const auto patterns = chosen(indexes);
        RC_ASSERT(ok(with_patterns(patterns), text) ==
                  any_single_accepts(patterns, text));
      }));
}

TEST_CASE("simple_type_checker: a chain accepts a text exactly when each "
          "step accepts it",
          "[validation][simple_type][pattern]") {
  CHECK(rc::check("the steps are conjunctive", [] {
    const auto first =
        chosen(*rc::gen::nonEmpty(rc::gen::container<std::vector<std::size_t>>(
            rc::gen::inRange<std::size_t>(0, pattern_pool.size()))));
    const auto second =
        chosen(*rc::gen::nonEmpty(rc::gen::container<std::vector<std::size_t>>(
            rc::gen::inRange<std::size_t>(0, pattern_pool.size()))));
    const auto text = *small_text();
    facet_set a;
    a.patterns = first;
    facet_set b;
    b.patterns = second;
    const auto chain = compile_in({restriction("base", xs("string"), a),
                                   restriction("r", mine("base"), b)},
                                  "r");
    RC_ASSERT(ok(chain, text) == (any_single_accepts(first, text) &&
                                  any_single_accepts(second, text)));
  }));
}

TEST_CASE("simple_type_checker: the whiteSpace facet sets the whitespace rule",
          "[validation][simple_type][whitespace]") {
  facet_set collapse;
  collapse.whitespace = xb::whitespace_mode::collapse;
  collapse.enumeration = {"a b"};
  const auto c = restricted("string", collapse);
  expect_valid(c, {" a  b ", "a b", "\ta\nb"});
  expect_invalid(c, {"ab", "a  c"});
  CHECK(c.normalize(" a  b ") == "a b");

  facet_set replace;
  replace.whitespace = xb::whitespace_mode::replace;
  replace.enumeration = {"a b"};
  const auto r = restricted("string", replace);
  expect_valid(r, {"a b", "a\tb", "a\nb"});
  expect_invalid(r, {" a b", "a  b"});
  CHECK(r.normalize("a\tb ") == "a b ");
}

TEST_CASE("simple_type_checker: a whiteSpace facet does not weaken the base",
          "[validation][simple_type][whitespace]") {
  facet_set preserve;
  preserve.whitespace = xb::whitespace_mode::preserve;
  // xs:token collapses: preserve cannot weaken the rule.
  CHECK(restricted("token", preserve).normalize("  a  b ") == "a b");
  // A step of the chain cannot weaken a step before it.
  facet_set collapse;
  collapse.whitespace = xb::whitespace_mode::collapse;
  facet_set replace;
  replace.whitespace = xb::whitespace_mode::replace;
  const auto chain = compile_in({restriction("base", xs("string"), collapse),
                                 restriction("r", mine("base"), replace)},
                                "r");
  CHECK(chain.normalize("  a  b ") == "a b");
  // A step that strengthens the rule: replace, then collapse.
  const auto up = compile_in({restriction("base", xs("string"), replace),
                              restriction("r", mine("base"), collapse)},
                             "r");
  CHECK(up.normalize("  a\t b ") == "a b");
  // No facet keeps the rule of the base type.
  const auto kept = compile_in({restriction("base", xs("string"), collapse),
                                restriction("r", mine("base"), facet_set{})},
                               "r");
  CHECK(kept.normalize("  a  b ") == "a b");
}

TEST_CASE("simple_type_checker: a list or union ignores a whiteSpace facet "
          "that would weaken it",
          "[validation][simple_type][whitespace]") {
  facet_set preserve;
  preserve.whitespace = xb::whitespace_mode::preserve;
  const auto list = compile_in({list_of("l", xs("int"), preserve)}, "l");
  CHECK(ok(list, " 1  2 "));
}
