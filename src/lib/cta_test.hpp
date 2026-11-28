#pragma once

// The tests of conditional type assignment (xs:alternative) that xb
// supports.  The code generator and the validator share this reader, so a
// test has the same meaning in both.
//
// The subset is:
//   @name = 'value'
//   @name != 'value'
// where name is an NCName (an attribute without a namespace), and the
// value is in single or double quotes and holds no quote mark of the same
// kind.  XML white space (space, tab, line feed, carriage return) may stand
// around each token.  Every other XPath expression is outside the subset.
//
// Meaning.  The test is true for an element when the element has the
// attribute `name`, and the value of the attribute is (for =) or is not
// (for !=) equal to `value` as a string.  When the element has no such
// attribute, both forms are false (XPath compares the empty sequence).  An
// absent attribute is not an attribute with an empty value: for the test
// @a != 'v', an element without a is false, and an element with a="" is
// true.
//
// One definition.  holds() is the definition of the meaning.  The validator
// calls it.  cpp_condition() writes C++ code with the same meaning for the
// readers that the code generator makes: the code looks for the attribute
// (xml_reader::attribute_value() gives the empty string for an absent
// attribute, so it cannot tell the two cases apart).
//
// One reader.  parse_cta_test() is the only way to make a cta_condition.  The
// operator is an enumeration, and only cpp_condition() maps it to the text
// of C++.  So no caller can paste a text into the generated code.
//
// One message.  require_cta_test() is parse_cta_test() for a caller that
// cannot go on without a test.  It throws one message for the grammar of
// the validator and for the code generator.
//
// Laws (test/unit/validation_features_test.cpp and
// test/unit/codegen_test.cpp check them):
//   - holds(std::nullopt) is false for each test.
//   - holds(v) for a present attribute is (v == value) for equal, and
//     (v != value) for not_equal.
//   - The validator selects the type of a type alternative as holds() says.
//   - The code of cpp_condition() has no call that gives the empty string for
//     an absent attribute.
//   - A value with a quote mark, a backslash, a line feed, a carriage return
//     or a tab has the same meaning in the generated reader and in the
//     validator (test/feature/codegen_compile_test.cpp).
//   - The generator and the grammar refuse a test outside the subset with the
//     same message.

#include <xb/qname.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace xb {

  /// The comparison of a test.
  enum class cta_operator { equal, not_equal };

  /// A test in the subset.  Only parse_cta_test() makes one.
  class cta_condition {
  public:
    /// The attribute of the test: a name without a namespace.
    const qname&
    attribute() const {
      return attribute_;
    }

    cta_operator
    op() const {
      return op_;
    }

    const std::string&
    value() const {
      return value_;
    }

    /// The meaning of the test.  `attribute` is the value of the attribute
    /// `attribute()` of the element, or std::nullopt when the element has no
    /// such attribute.
    bool
    holds(std::optional<std::string_view> attribute) const;

    /// A C++ expression of type bool with the meaning of holds().  It reads
    /// the current element of the xml_reader that the C++ name `reader`
    /// stands for.
    std::string
    cpp_condition(const std::string& reader) const;

  private:
    friend std::optional<cta_condition>
    parse_cta_test(const std::string& xpath);

    cta_condition(qname attribute, cta_operator op, std::string value)
        : attribute_(std::move(attribute)), op_(op), value_(std::move(value)) {}

    qname attribute_;
    cta_operator op_;
    std::string value_;
  };

  /// Reads a test of the subset.  Returns nullopt for each other text.
  std::optional<cta_condition>
  parse_cta_test(const std::string& xpath);

  /// Reads a test of the subset.  `element` is the element declaration that
  /// has the test, for the message.
  /// @throws std::invalid_argument for each other text.  The message names
  ///         the test, the element and the subset.
  cta_condition
  require_cta_test(const std::string& xpath, const qname& element);

} // namespace xb
