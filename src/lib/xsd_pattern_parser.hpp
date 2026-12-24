#pragma once

// XSD 1.1 Part 2, Appendix G, productions 64–98. Parse the entire
// expression before checking engine capabilities. Grouping, branching and
// repetition have common semantics, so a flat sequence preserves their
// structure without recursion. A character atom denotes a union of sets.
#include "xml_names.hpp"
#include <xb/schema_error.hpp>

#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace xb::pattern_detail {
  enum class set_kind { range, shorthand, category, block };

  struct member {
    set_kind kind;
    char32_t low{}, high{};
    std::string_view name{};
    bool inverse{};
  };

  struct piece {
    std::string syntax;
    std::vector<member> members;
    bool inverse{};
  };

  class parser {
    std::string_view input_;
    std::size_t at_ = 0;
    std::string_view limitation_;

    [[noreturn]] void
    invalid() const {
      throw std::invalid_argument("Invalid XSD pattern at byte " +
                                  std::to_string(at_));
    }

    bool
    starts(std::string_view prefix) const {
      return input_.substr(at_).starts_with(prefix);
    }

    bool
    take(char c) {
      if (at_ < input_.size() && input_[at_] == c) {
        ++at_;
        return true;
      }
      return false;
    }

    void
    require(char c) {
      if (!take(c)) invalid();
    }

    static bool
    category(std::string_view name) {
      constexpr std::string_view groups[] = {
          "Lultmo", "Mnce", "Ndlo", "Pcdseifo", "Zslp", "Smcko", "Ccfon"};
      for (auto group : groups) {
        if (name.front() == group.front())
          return name.size() == 1 ||
                 (name.size() == 2 &&
                  group.substr(1).find(name[1]) != name.npos);
      }
      return false;
    }

    member
    property(bool inverse) {
      require('{');
      const auto end = input_.find('}', at_);
      if (end == input_.npos || end == at_) invalid();
      const auto name = input_.substr(at_, end - at_);
      at_ = end + 1;
      if (category(name)) return {set_kind::category, 0, 0, name, inverse};
      if (name.starts_with("Is") && name.size() > 2 &&
          name.find_first_not_of(
              "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-",
              2) == input_.npos)
        return {set_kind::block, 0, 0, name.substr(2), inverse};
      invalid();
    }

    member
    character() {
      if (take('\\')) {
        if (at_ == input_.size()) invalid();
        const auto name = input_.substr(at_++, 1);
        const char c = name.front();
        if (c == 'p' || c == 'P') return property(c == 'P');
        if (std::string_view("sSiIcCdDwW").find(c) != input_.npos)
          return {set_kind::shorthand, 0, 0, name, c >= 'A' && c <= 'Z'};
        if (std::string_view(R"(nrt\|.?*+(){}-[]^)").find(c) == input_.npos)
          invalid();
        const char32_t value = c == 'n'   ? '\n'
                               : c == 'r' ? '\r'
                               : c == 't' ? '\t'
                                          : c;
        return {set_kind::range, value, value};
      }
      if (at_ == input_.size() || starts("[") || starts("]")) invalid();
      const auto [value, length] = decode_utf8(input_, at_);
      if (value == invalid_code_point || value == 0) invalid();
      const auto bytes = input_.substr(at_, length);
      at_ += length;
      return {set_kind::range, value, value, bytes};
    }

    member
    group_part() {
      const bool hyphen = starts("-");
      auto first = character();
      // G.4.1: a trailing hyphen and the hyphen before a subtraction
      // are literals. Only a single character can start a range.
      if (first.kind == set_kind::range && starts("-") && !starts("-]") &&
          !starts("-[") && !starts("--[")) {
        ++at_;
        if (hyphen || starts("-")) invalid();
        const auto last = character();
        if (last.kind != set_kind::range || last.low < first.low) invalid();
        first.high = last.low;
      }
      return first;
    }

    piece
    group() {
      piece result;
      std::size_t depth = 0;
      do {
        require('[');
        result.inverse = take('^');
        result.members.clear();
        do {
          result.members.push_back(group_part());
        } while (!starts("]") && !starts("-["));
        ++depth;
      } while (take('-'));
      if (depth > 1)
        limitation_ = "Character-class subtraction is unsupported.";
      for (; depth; --depth)
        require(']');
      return result;
    }

    std::string_view
    number() {
      const auto start = at_;
      while (at_ < input_.size() && input_[at_] >= '0' && input_[at_] <= '9')
        ++at_;
      if (at_ == start) invalid();
      auto digits = input_.substr(start, at_ - start);
      while (digits.size() > 1 && digits.front() == '0')
        digits.remove_prefix(1);
      if (digits.size() > 4 || (digits.size() == 4 && digits > "1000"))
        limitation_ = "Pattern repetition exceeds 1000.";
      return digits;
    }

    std::string
    quantifier() {
      if (take('{')) {
        const auto low = number();
        std::string result = "{" + std::string(low);
        if (take(',')) {
          result += ',';
          if (!starts("}")) {
            const auto high = number();
            if (high.size() < low.size() ||
                (high.size() == low.size() && high < low))
              invalid();
            result += high;
          }
        }
        require('}');
        return result + "}";
      }
      if (take('?') || take('*') || take('+'))
        return std::string(1, input_[at_ - 1]);
      return {};
    }

    piece
    atom() {
      if (starts("[")) return group();
      if (take('.'))
        return {
            "", {{set_kind::range, 10, 10}, {set_kind::range, 13, 13}}, true};
      if (std::string_view("?*+{}]").find(input_[at_]) != input_.npos)
        invalid();
      return {"", {character()}};
    }

  public:
    explicit parser(std::string_view input) : input_(input) {}

    std::vector<piece>
    parse() {
      std::vector<piece> result;
      std::size_t depth = 0;
      while (at_ < input_.size()) {
        if (take('(')) {
          if (++depth > 256) limitation_ = "Pattern nesting exceeds 256.";
          result.push_back({"(?:", {}});
        } else if (take('|')) {
          result.push_back({"|", {}});
        } else {
          if (take(')')) {
            if (!depth) invalid();
            --depth;
            result.push_back({")", {}});
          } else {
            result.push_back(atom());
          }
          result.back().syntax += quantifier();
        }
      }
      if (depth) invalid();
      if (!limitation_.empty())
        throw unsupported_schema(std::string(limitation_));
      return result;
    }
  };
} // namespace xb::pattern_detail
