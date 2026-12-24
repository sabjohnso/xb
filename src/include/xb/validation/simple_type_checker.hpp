#pragma once

/// @file
/// The simple-type checker of the validator.
///
/// A simple_type_checker decides whether a text is a valid lexical form of
/// one simple type, and whether two texts denote the same value.  It covers
/// all XSD 1.1 built-in simple types, and the named simple types of a
/// schema_set: restriction chains, list types and union types.
///
/// Meaning.  A type T has a whitespace rule ws(T), a set of lexical forms
/// and a value space.
///   - normalize(T, x) applies ws(T) to x: preserve, replace or collapse.
///     A restriction takes the rule of its base type.  A built-in list type
///     collapses.  A union does not change the text: each member applies its
///     own rule to the original text.
///   - check(T, x) accepts x when normalize(T, x) is a lexical form of T and
///     every step of the restriction chain of T holds for it.  A step holds
///     when the value of x satisfies each facet of the step: enumeration (in
///     the value space), pattern (anchored, on the normalized text), the four
///     bounds (in the order of the value space), the three length facets and
///     the two digit facets.
///   - A list type splits the normalized text at the spaces and checks each
///     item with the item type.  The length facets count items.
///   - A union type accepts x when some member type accepts x.  A value of a
///     union belongs to the first member that accepts the text.
///   - same_value(T, a, b) holds when a and b are valid and denote the same
///     value.  Values of different primitive types are never the same.
///
/// Laws (in the xb source tree,
/// test/unit/validation_simple_type_checker_test.cpp checks them):
///   - normalize is idempotent, and check(x) == check(normalize(x)).
///   - same_value is symmetric, and same_value(x, x) holds exactly when x is
///     valid.
///   - A bounded integer type accepts the decimal text of an integer
///     exactly when the integer is in the range of the type.
///   - A restriction never accepts a text that its base type rejects.
///   - A union accepts x exactly when some member accepts x.
///   - A list accepts the join of items exactly when each item is valid and
///     the number of items satisfies the length facets.
///   - An enumeration accepts exactly the listed values, compared in the
///     value space ("1.0" and "1" are the same decimal).
///
/// Limits of this implementation (XSD allows implementation limits):
///   - A number has at most 4096 digits (the limit of xb::decimal).
///   - A year, and each number of a duration, has at most 9 digits.
///   - A time has at most 9 significant digits after the decimal point.
///   - The dates and times of a zone-less value are ordered against the
///     values with a zone by the rule of XSD: a difference of 14 hours or
///     less is not decidable, and the bounds then reject the value.
///   - Patterns match whole UTF-8 strings (XSD 1.1 Part 2, Appendix G).
///     Both engines count code points and implement \s, \d, \w, \i, \c
///     and their complements. Explicit Unicode properties, blocks and
///     non-ASCII ranges require RE2. Neither supports class subtraction.
///     See docs/guides/validation.md for limits and Unicode versions.
///   - Bounds on a type without an order (string, boolean, binary types)
///     are ignored.  Length facets on a type without a length (the numbers
///     and the date and time types) are ignored.
///
/// A simple_type_checker is an immutable value.  A copy shares the compiled
/// type with the original.  A program that does not use the validator does
/// not link this code.

#include <xb/naming.hpp>
#include <xb/qname.hpp>
#include <xb/schema_error.hpp>
#include <xb/schema_set.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace xb::validation {

  /// The pattern engine that the validator uses when the caller does not
  /// select one: re2 when the library is built with XB_HAS_RE2, else
  /// std_regex.  SECURITY.md requires RE2 where the choice is xb's, because
  /// std::regex can take exponential time on a hostile document (for
  /// example the pattern "(.*)*c" on a long text).
  xb::validation_engine
  default_pattern_engine() noexcept;

  /// Options of compile_simple_type.
  struct simple_type_options {
    /// The engine for the pattern facets.  re2 is available only when the
    /// library is built with XB_HAS_RE2.  Select std_regex only for trusted
    /// documents: its time can grow exponentially with the text.
    xb::validation_engine pattern_engine = default_pattern_engine();
  };

  /// Tells whether a namespace prefix is bound in the scope of a value.  The
  /// checker calls it for the prefix of each QName and NOTATION value.
  /// Empty URI means an unbound prefix or an absent default namespace.
  using namespace_resolver = std::function<std::string_view(std::string_view)>;
  using prefix_check = std::function<bool(std::string_view prefix)>;

  /// The compiled form of one simple type.
  namespace detail {
    struct value_access;
    class table_stream;
  } // namespace detail

  class simple_type_checker {
    friend struct detail::value_access;
    friend class detail::table_stream;

  public:
    /// Returns std::nullopt when text is a valid lexical form of the type
    /// (after the whitespace rule).  Returns a short reason otherwise.
    std::optional<std::string>
    check(std::string_view text) const;

    /// As check(text).  A QName value or a NOTATION value with a prefix is
    /// valid only when bound(prefix) is true.  An empty `bound` accepts each
    /// prefix.
    std::optional<std::string>
    check(std::string_view text, const prefix_check& bound) const;

    std::optional<std::string>
    check_resolved(std::string_view text,
                   const namespace_resolver& resolve) const;
    bool
    same_value_resolved(std::string_view a, const namespace_resolver& left,
                        std::string_view b,
                        const namespace_resolver& right) const;

    /// Returns the text after the whitespace rule of the type.
    std::string
    normalize(std::string_view text) const;

    /// Returns true when a and b are valid and denote the same value.
    bool
    same_value(std::string_view a, std::string_view b) const;

  private:
    struct impl;

    explicit simple_type_checker(std::shared_ptr<const impl> compiled);

    friend simple_type_checker
    compile_simple_type(const schema_set& schemas, const qname& type,
                        const simple_type_options& options);

    std::shared_ptr<const impl> impl_;
  };

  /// Returns true when type is a built-in simple type of XSD 1.1.  The
  /// namespace of type is "http://www.w3.org/2001/XMLSchema".
  bool
  is_builtin_simple_type(const qname& type);

  /// Compiles a built-in type, or a named simple type of schemas with its
  /// whole restriction chain.  Throws std::invalid_argument when the type is
  /// neither built-in nor in schemas, when the types form a cycle, or when a
  /// facet value is not valid for its type. Catch xb::unsupported_schema
  /// first to distinguish unavailable engines and unsupported patterns
  /// from malformed XSD. An ordinary pattern mismatch fails validation.
  simple_type_checker
  compile_simple_type(const schema_set& schemas, const qname& type,
                      const simple_type_options& options = {});

} // namespace xb::validation
