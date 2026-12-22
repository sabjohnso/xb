#include "xpath.hpp"
#include "../xml_names.hpp"
#include "common_names.hpp"
#include <charconv>
#include <cmath>
#include <xb/schema_error.hpp>

namespace xb::validation::detail {
  namespace {
    using namespace std::string_view_literals;

    struct operand {
      enum class kind { literal, number, value, attribute, child, count };
      kind source;
      std::string token;
      std::string uri = {};

      std::vector<std::string_view>
      values(const subtree& node) const {
        switch (source) {
          case kind::value:
            if (token == "$value" && !node.parsed) return {};
            return {node.text};
          case kind::attribute: {
            auto it = node.attributes.find(qname("", token));
            if (it != node.attributes.end()) return {it->second.text};
            return {};
          }
          case kind::child:
          case kind::count: {
            std::vector<std::string_view> out;
            for (const auto* child : node.children)
              if (token == "*" || child->name == qname(uri, token))
                out.push_back(child->text);
            return out;
          }
          default:
            return {token};
        }
      }
    };

    std::optional<double>
    number(std::string_view text) {
      text = trimmed(text);
      if (text.empty()) return {};
      double n = 0;
      const auto r = std::from_chars(text.data(), text.data() + text.size(), n);
      if (r.ec == std::errc{} && r.ptr == text.data() + text.size() &&
          std::isfinite(n))
        return n;
      return {};
    }

    [[noreturn]] void
    unsupported(std::string_view text) {
      throw unsupported_schema("XPath expression is not supported: " +
                               std::string(text));
    }

    operand
    read_operand(std::string_view text, std::string_view uri) {
      using kind = operand::kind;
      text = trimmed(text);
      if (text == "$value" || text == ".")
        return {kind::value, std::string(text)};
      if (text.size() >= 2 && (text.front() == '\'' || text.front() == '"') &&
          text.find(text.front(), 1) == text.size() - 1)
        return {kind::literal, std::string(text.substr(1, text.size() - 2))};
      if (number(text)) return {kind::number, std::string(text)};
      if (text.starts_with('@') && is_ncname(text.substr(1)))
        return {kind::attribute, std::string(text.substr(1))};
      const bool count = text.starts_with("count(") && text.ends_with(')');
      if (count) text = trimmed(text.substr(6, text.size() - 7));
      if (is_ncname(text) || text == "*")
        return {count ? kind::count : kind::child, std::string(text),
                std::string(uri)};
      unsupported(text);
    }

    // Split only outside parentheses and quoted literals.
    std::size_t
    split(std::string_view text, std::string_view op) {
      int depth = 0;
      char quote = 0;
      for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
          if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"')
          quote = c;
        else if (c == '(')
          ++depth;
        else if (c == ')')
          --depth;
        else if (depth == 0 && text.substr(i).starts_with(op))
          return i;
      }
      return text.npos;
    }

    template <class T>
    bool
    compare_operands(T a, T b, std::string_view op) {
      if (op == "=" || op == "eq") return a == b;
      if (op == "!=" || op == "ne") return a != b;
      if (op == "<" || op == "lt") return a < b;
      if (op == "<=" || op == "le") return a <= b;
      if (op == ">" || op == "gt") return a > b;
      return a >= b;
    }

    std::function<bool(const subtree&)>
    comparison(operand left, operand right, std::string_view op) {
      return [left = std::move(left), right = std::move(right),
              op](const subtree& node) {
        using kind = operand::kind;
        auto a = left.values(node);
        auto b = right.values(node);
        std::string na, nb;
        if (left.source == kind::count) {
          na = std::to_string(a.size());
          a = {na};
        }
        if (right.source == kind::count) {
          nb = std::to_string(b.size());
          b = {nb};
        }
        if (op.front() >= 'a' && (a.size() != 1 || b.size() != 1)) return false;
        const bool numeric =
            left.source == kind::number || right.source == kind::number ||
            left.source == kind::count || right.source == kind::count;
        for (auto x : a)
          for (auto y : b) {
            if (numeric) {
              auto p = number(x), q = number(y);
              if (p && q && compare_operands(*p, *q, op)) return true;
            } else if (compare_operands(x, y, op))
              return true;
          }
        return false;
      };
    }

    std::function<bool(const subtree&)>
    compile(std::string_view text, unsigned depth, std::string_view uri) {
      if (depth > 64) unsupported(text);
      text = trimmed(text);
      for (auto op : {" or "sv, " and "sv}) {
        auto at = split(text, op);
        if (at != text.npos) {
          auto a = compile(text.substr(0, at), depth + 1, uri);
          auto b = compile(text.substr(at + op.size()), depth + 1, uri);
          return [a, b, op](const subtree& n) {
            return op == " or " ? a(n) || b(n) : a(n) && b(n);
          };
        }
      }
      for (auto op : {" eq "sv, " ne "sv, " le "sv, " lt "sv, " ge "sv,
                      " gt "sv, "!="sv, "<="sv, ">="sv, "="sv, "<"sv, ">"sv}) {
        auto at = split(text, op);
        if (at != text.npos)
          return comparison(read_operand(text.substr(0, at), uri),
                            read_operand(text.substr(at + op.size()), uri),
                            trimmed(op));
      }
      if (text == "true()" || text == "false()")
        return [yes = text == "true()"](const subtree&) { return yes; };
      if (text.ends_with(')')) {
        if (text.starts_with('('))
          return compile(text.substr(1, text.size() - 2), depth + 1, uri);
        if (text.starts_with("not(")) {
          auto inner = compile(text.substr(4, text.size() - 5), depth + 1, uri);
          return [inner](const subtree& n) { return !inner(n); };
        }
        for (auto prefix : {"exists("sv, "empty("sv}) {
          if (text.starts_with(prefix)) {
            auto arg = read_operand(
                text.substr(prefix.size(), text.size() - prefix.size() - 1),
                uri);
            return [arg, prefix](const subtree& n) {
              return (arg.source != operand::kind::count &&
                      arg.values(n).empty()) == (prefix == "empty(");
            };
          }
        }
      }
      auto path = read_operand(text, uri);
      if (path.source == operand::kind::child ||
          path.source == operand::kind::attribute)
        return [path](const subtree& n) { return !path.values(n).empty(); };
      unsupported(text);
    }
  } // namespace

  predicate
  compile_predicate(std::string_view text, std::string_view uri) {
    return {std::string(text), std::string(uri), compile(text, 0, uri)};
  }
} // namespace xb::validation::detail
