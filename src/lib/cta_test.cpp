#include "cta_test.hpp"
#include <xb/schema_error.hpp>

#include "validation/common_names.hpp"
#include "xml_names.hpp"

#include <stdexcept>
#include <string_view>
#include <utility>

namespace xb {

  namespace {

    using validation::detail::describe;
    using validation::detail::trimmed;

    // The text between a pair of quote marks, when `text` is one quoted
    // string with no quote mark of the same kind inside.
    std::optional<std::string_view>
    unquoted(std::string_view text) {
      const bool quoted = text.size() >= 2 &&
                          (text.front() == '\'' || text.front() == '"') &&
                          text.back() == text.front();
      if (quoted) {
        const auto inner = text.substr(1, text.size() - 2);
        if (inner.find(text.front()) == std::string_view::npos) {
          return inner;
        } else {
          return std::nullopt;
        }
      } else {
        return std::nullopt;
      }
    }

    // The parts of a test that has the form of the subset.
    struct test_parts {
      std::string name;
      cta_operator op;
      std::string value;
    };

    // `text` is the part after the "@".  The first "=" is the operator, or
    // the end of "!=", because a name has no "=" or "!", and a value comes
    // after the operator.
    std::optional<test_parts>
    parts_after_at(std::string_view text) {
      const auto equals = text.find('=');
      if (equals == std::string_view::npos) {
        return std::nullopt;
      } else {
        const bool not_equal = equals > 0 && text[equals - 1] == '!';
        const auto name = trimmed(text.substr(0, equals - (not_equal ? 1 : 0)));
        const auto value = unquoted(trimmed(text.substr(equals + 1)));
        if (is_ncname(name) && value) {
          return test_parts{std::string(name),
                            not_equal ? cta_operator::not_equal
                                      : cta_operator::equal,
                            std::string(*value)};
        } else {
          return std::nullopt;
        }
      }
    }

    std::optional<test_parts>
    parts_of(const std::string& xpath) {
      const auto text = trimmed(xpath);
      if (!text.empty() && text.front() == '@') {
        return parts_after_at(text.substr(1));
      } else {
        return std::nullopt;
      }
    }

    // The operator in C++ code.  This is the one place of the mapping.
    const char*
    cpp_operator(cta_operator op) {
      return op == cta_operator::equal ? "==" : "!=";
    }

    // The text of a C++ string literal for `text`, with the quote marks.
    std::string
    cpp_literal(std::string_view text) {
      std::string out = "\"";
      for (const char c : text) {
        switch (c) {
          case '"':
            out += "\\\"";
            break;
          case '\\':
            out += "\\\\";
            break;
          case '\n':
            out += "\\n";
            break;
          case '\r':
            out += "\\r";
            break;
          case '\t':
            out += "\\t";
            break;
          default:
            out += c;
            break;
        }
      }
      return out + '"';
    }

  } // namespace

  bool
  cta_condition::holds(std::optional<std::string_view> attribute) const {
    return attribute.has_value() &&
           ((*attribute == value_) == (op_ == cta_operator::equal));
  }

  std::string
  cta_condition::cpp_condition(const std::string& reader) const {
    return "[&] { for (std::size_t i = 0; i < " + reader +
           ".attribute_count(); ++i) { if (" + reader +
           ".attribute_name(i) == xb::qname{\"\", " +
           cpp_literal(attribute_.local_name()) + "}) { return " + reader +
           ".attribute_value(i) " + cpp_operator(op_) + " " +
           cpp_literal(value_) + "; } } return false; }()";
  }

  std::optional<cta_condition>
  parse_cta_test(const std::string& xpath) {
    const auto parts = parts_of(xpath);
    if (parts.has_value()) {
      return cta_condition(qname("", parts->name), parts->op, parts->value);
    } else {
      return std::nullopt;
    }
  }

  cta_condition
  require_cta_test(const std::string& xpath, const qname& element) {
    auto test = parse_cta_test(xpath);
    if (test.has_value()) {
      return std::move(*test);
    } else {
      throw unsupported_schema(
          "The type alternative test '" + xpath + "' of the element " +
          describe(element) +
          " is not supported.  Use @name = 'value' or @name != 'value'.");
    }
  }

} // namespace xb
