#include "lexical_rules.hpp"

#include "../xsd_builtin_names.hpp"

#include <algorithm>
#include <array>

namespace xb::validation::detail {

  // -- The dispatch by rule

  parse_outcome
  accepted(value v) {
    return parse_outcome{std::move(v), {}};
  }

  parse_outcome
  rejected(std::string reason) {
    return parse_outcome{std::nullopt, std::move(reason)};
  }

  parse_outcome
  parse_lexical(rule r, std::string_view text) {
    switch (r) {
      case rule::decimal:
      case rule::integer:
      case rule::float32:
      case rule::float64:
        return parse_number_rule(r, text);
      case rule::duration:
      case rule::day_time_duration:
      case rule::year_month_duration:
      case rule::date_time:
      case rule::date_time_stamp:
      case rule::time:
      case rule::date:
      case rule::g_year_month:
      case rule::g_year:
      case rule::g_month_day:
      case rule::g_day:
      case rule::g_month:
        return parse_temporal_rule(r, text);
      case rule::any_simple:
      case rule::string:
      case rule::name:
      case rule::ncname:
      case rule::nmtoken:
      case rule::language:
      case rule::qname:
      case rule::notation:
      case rule::any_uri:
      case rule::boolean:
      case rule::hex_binary:
      case rule::base64_binary:
        return parse_text_rule(r, text);
    }
    return rejected("The type has no lexical rule.");
  }

  primitive
  primitive_of(rule r) {
    switch (r) {
      case rule::any_simple:
      case rule::string:
      case rule::name:
      case rule::ncname:
      case rule::nmtoken:
      case rule::language:
        return primitive::string;
      case rule::qname:
        return primitive::qname;
      case rule::notation:
        return primitive::notation;
      case rule::any_uri:
        return primitive::any_uri;
      case rule::boolean:
        return primitive::boolean;
      case rule::decimal:
      case rule::integer:
        return primitive::decimal;
      case rule::float32:
        return primitive::float32;
      case rule::float64:
        return primitive::float64;
      case rule::duration:
      case rule::day_time_duration:
      case rule::year_month_duration:
        return primitive::duration;
      case rule::date_time:
      case rule::date_time_stamp:
        return primitive::date_time;
      case rule::time:
        return primitive::time;
      case rule::date:
        return primitive::date;
      case rule::g_year_month:
        return primitive::g_year_month;
      case rule::g_year:
        return primitive::g_year;
      case rule::g_month_day:
        return primitive::g_month_day;
      case rule::g_day:
        return primitive::g_day;
      case rule::g_month:
        return primitive::g_month;
      case rule::hex_binary:
        return primitive::hex_binary;
      case rule::base64_binary:
        return primitive::base64_binary;
    }
    return primitive::string;
  }

  // -- The table of built-in types

  namespace {

    using ws = whitespace_mode;

    constexpr builtin_type
    atom(std::string_view name, rule r, ws mode = ws::collapse) {
      return builtin_type{name, r, mode, {}, {}, {}};
    }

    constexpr builtin_type
    list(std::string_view name, std::string_view item) {
      return builtin_type{name, rule::any_simple, ws::collapse, item, {}, {}};
    }

    constexpr builtin_type
    ranged(std::string_view name, std::string_view min, std::string_view max) {
      return builtin_type{name, rule::integer, ws::collapse, {}, min, max};
    }

    constexpr std::array builtin_table = {
        atom("anySimpleType", rule::any_simple, ws::preserve),
        atom("anyAtomicType", rule::any_simple, ws::preserve),
        atom("string", rule::string, ws::preserve),
        atom("normalizedString", rule::string, ws::replace),
        atom("token", rule::string),
        atom("language", rule::language),
        atom("Name", rule::name),
        atom("NCName", rule::ncname),
        atom("ID", rule::ncname),
        atom("IDREF", rule::ncname),
        atom("ENTITY", rule::ncname),
        atom("NMTOKEN", rule::nmtoken),
        list("IDREFS", "IDREF"),
        list("ENTITIES", "ENTITY"),
        list("NMTOKENS", "NMTOKEN"),
        atom("QName", rule::qname),
        atom("NOTATION", rule::notation),
        atom("anyURI", rule::any_uri),
        atom("boolean", rule::boolean),
        atom("decimal", rule::decimal),
        atom("integer", rule::integer),
        ranged("nonPositiveInteger", "", "0"),
        ranged("negativeInteger", "", "-1"),
        ranged("long", "-9223372036854775808", "9223372036854775807"),
        ranged("int", "-2147483648", "2147483647"),
        ranged("short", "-32768", "32767"),
        ranged("byte", "-128", "127"),
        ranged("nonNegativeInteger", "0", ""),
        ranged("unsignedLong", "0", "18446744073709551615"),
        ranged("unsignedInt", "0", "4294967295"),
        ranged("unsignedShort", "0", "65535"),
        ranged("unsignedByte", "0", "255"),
        ranged("positiveInteger", "1", ""),
        atom("float", rule::float32),
        atom("double", rule::float64),
        atom("duration", rule::duration),
        atom("dayTimeDuration", rule::day_time_duration),
        atom("yearMonthDuration", rule::year_month_duration),
        atom("dateTime", rule::date_time),
        atom("dateTimeStamp", rule::date_time_stamp),
        atom("time", rule::time),
        atom("date", rule::date),
        atom("gYearMonth", rule::g_year_month),
        atom("gYear", rule::g_year),
        atom("gMonthDay", rule::g_month_day),
        atom("gDay", rule::g_day),
        atom("gMonth", rule::g_month),
        atom("hexBinary", rule::hex_binary),
        atom("base64Binary", rule::base64_binary)};

    // The rule table names the types of the one table of built-in simple
    // types, in the same order.  schema_set resolves a type reference with
    // that table, so the validator and the schema set know the same types.
    static_assert(std::ranges::equal(builtin_table,
                                     xb::detail::builtin_simple_type_names, {},
                                     &builtin_type::name),
                  "builtin_table and builtin_simple_type_names "
                  "(xsd_builtin_names.hpp) must name the same types in the "
                  "same order");

  } // namespace

  const builtin_type*
  find_builtin_type(std::string_view local_name) {
    for (const auto& entry : builtin_table) {
      if (entry.name == local_name) { return &entry; }
    }
    return nullptr;
  }

} // namespace xb::validation::detail
