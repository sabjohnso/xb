#pragma once

#include "pattern_classes.hpp"
#include "unicode_blocks.hpp"
#include "xsd_pattern_parser.hpp"
#include <xb/naming.hpp>

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xb {
  enum class pattern_dialect { re2, std_regex };

  namespace pattern_detail {
    using xml_name_ranges::code_range;
    constexpr std::array<code_range, 3> spaces = {
        {{9, 10}, {13, 13}, {32, 32}}};

    inline constexpr char32_t last_code_point = 0x10FFFF;
    inline constexpr code_range surrogates = {0xD800, 0xDFFF};

    // -- Ranges

    // The ranges between the ranges (sorted, no overlap) up to the limit.
    // The surrogates are not characters, so the result has none.
    inline std::vector<code_range>
    complement(std::span<const code_range> ranges, char32_t limit) {
      std::vector<code_range> out;
      char32_t next = 0;
      bool open = true; // there is a character at or after next
      for (const auto& r : ranges) {
        if (open && r.low > next) { out.push_back({next, r.low - 1}); }
        open = r.high < limit;
        next = r.high + 1;
      }
      if (open) { out.push_back({next, limit}); }
      std::vector<code_range> without_surrogates;
      for (const auto& r : out) {
        if (r.high < surrogates.low || r.low > surrogates.high) {
          without_surrogates.push_back(r);
        } else {
          if (r.low < surrogates.low) {
            without_surrogates.push_back({r.low, surrogates.low - 1});
          }
          if (r.high > surrogates.high) {
            without_surrogates.push_back({surrogates.high + 1, r.high});
          }
        }
      }
      return without_surrogates;
    }

    inline std::string
    hex_digits_of(char32_t code) {
      static constexpr char digits[] = "0123456789ABCDEF";
      std::string out;
      for (char32_t rest = code; rest != 0; rest >>= 4) {
        out.insert(out.begin(), digits[rest & 0xF]);
      }
      return out.empty() ? "0" : out;
    }

    // One code point as an escape.  The std_regex dialect has two hex
    // digits per byte.
    inline std::string
    code_escape(char32_t code, pattern_dialect dialect) {
      if (dialect == pattern_dialect::re2) {
        return "\\x{" + hex_digits_of(code) + "}";
      } else {
        return std::string("\\x") + (code < 0x10 ? "0" : "") +
               hex_digits_of(code);
      }
    }

    // The content of a character class for the ranges.
    inline std::string
    class_content(std::span<const code_range> ranges, pattern_dialect dialect) {
      std::string out;
      for (const auto& r : ranges) {
        out += code_escape(r.low, dialect);
        if (r.high != r.low) {
          out += '-';
          out += code_escape(r.high, dialect);
        }
      }
      return out;
    }

    inline std::string
    literal(char32_t c, pattern_dialect dialect) {
      if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
          (c >= 'A' && c <= 'Z') || c == ' ')
        return std::string(1, static_cast<char>(c));
      if (c == '\n') return "\\n";
      if (c == '\r') return "\\r";
      if (c == '$' || c == '^') return std::string("\\") + static_cast<char>(c);
      return code_escape(c, dialect);
    }

    inline std::string
    interval(const member& item, pattern_dialect dialect) {
      auto text = literal(item.low, dialect);
      if (item.high != item.low) text += "-" + literal(item.high, dialect);
      return text;
    }

    inline std::string
    bracket(std::string content, bool inverse) {
      return (inverse ? "[^" : "[") + content + "]";
    }

    inline void
    check_size(std::size_t size) {
      if (size > 1024 * 1024)
        throw unsupported_schema("Translated pattern exceeds 1 MiB.");
    }

    inline void
    append_branch(std::string& branches, const std::string& text) {
      if (!branches.empty()) branches += '|';
      branches += text;
    }

    // RE2's category C omits unassigned characters. Express it and \W
    // by negating the union of the other major categories.
    inline std::string
    re2_member(const member& item, bool& outside) {
      const auto ranges = [&](std::span<const code_range> set) {
        return class_content(item.inverse ? complement(set, last_code_point)
                                          : set,
                             pattern_dialect::re2);
      };
      constexpr std::string_view word = R"(\p{L}\p{M}\p{N}\p{S})";
      switch (item.kind) {
        case set_kind::range:
          return interval(item, pattern_dialect::re2);
        case set_kind::block: {
          const auto* entry = std::ranges::lower_bound(blocks, item.name, {},
                                                       &unicode_block::name);
          if (entry == std::end(blocks) || entry->name != item.name)
            throw unsupported_schema("Unknown Unicode block: " +
                                     std::string(item.name));
          if (entry->range.low >= surrogates.low &&
              entry->range.high <= surrogates.high)
            throw unsupported_schema("Surrogate blocks are unsupported.");
          return ranges(std::span(&entry->range, 1));
        }
        case set_kind::category:
          if (item.name == "Cn")
            throw unsupported_schema("RE2 lacks the Cn category.");
          if (item.name == "C") {
            outside = !item.inverse;
            return std::string(word) + R"(\p{P}\p{Z})";
          }
          return (item.inverse ? "\\P{" : "\\p{") + std::string(item.name) +
                 "}";
        case set_kind::shorthand:
          switch (item.name.front() | 32) {
            case 's':
              return ranges(spaces);
            case 'i':
              return ranges(xml_name_ranges::name_start_ranges);
            case 'c':
              return ranges(xml_name_ranges::name_char_ranges);
            case 'd':
              return item.inverse ? "\\P{Nd}" : "\\p{Nd}";
            default:
              outside = item.inverse;
              return std::string(word);
          }
      }
      throw std::logic_error("Unknown character set");
    }

    inline std::string
    re2_atom(const piece& atom) {
      std::string content, branches;
      for (const auto& item : atom.members) {
        bool outside = false;
        auto text = re2_member(item, outside);
        if (outside) {
          if (atom.members.size() == 1) return bracket(text, !atom.inverse);
          if (atom.inverse)
            throw unsupported_schema(
                "RE2 cannot intersect these character classes.");
          append_branch(branches, bracket(text, true));
        } else
          content += text;
        check_size(content.size() + branches.size());
      }
      if (branches.empty()) return bracket(content, atom.inverse);
      if (!content.empty()) append_branch(branches, bracket(content, false));
      return "(?:" + branches + ")";
    }

    // On UTF-8 input, consume a lead byte and exactly its continuation
    // bytes. A negative lookahead alone would consume no character.
    inline constexpr char scalar[] =
        R"((?:[\x00-\x7F]|[\xC2-\xDF][\x80-\xBF]|[\xE0-\xEF][\x80-\xBF]{2}|[\xF0-\xF4][\x80-\xBF]{3}))";

    inline std::string
    invert(const std::string& expression) {
      return "(?:(?!" + expression + ")" + scalar + ")";
    }

    inline std::string
    byte_member(const member& item) {
      if (item.kind == set_kind::range) {
        if (item.low != item.high)
          throw unsupported_schema("Non-ASCII ranges require RE2.");
        // Encode a single non-ASCII literal as one quantifiable atom.
        std::string bytes;
        for (unsigned char byte : item.name)
          bytes += code_escape(byte, pattern_dialect::std_regex);
        return "(?:" + bytes + ")";
      }
      if (item.kind != set_kind::shorthand)
        throw unsupported_schema(
            "Unicode property and block escapes require RE2.");
      switch (item.name.front() | 32) {
        case 'd':
          return utf8_digit;
        case 'w':
          return utf8_word;
        case 'i':
          return utf8_start;
        case 'c':
          return utf8_name;
        default:
          return bracket(class_content(spaces, pattern_dialect::std_regex),
                         false);
      }
    }

    inline std::string
    byte_atom(const piece& atom) {
      std::string ascii, branches;
      for (const auto& item : atom.members) {
        if (item.kind == set_kind::range && item.high < 128)
          ascii += interval(item, pattern_dialect::std_regex);
        else {
          auto text = byte_member(item);
          append_branch(branches, item.inverse ? invert(text) : text);
        }
        check_size(ascii.size() + branches.size());
      }
      const bool mixed = !branches.empty() && atom.members.size() > 1;
      if (!ascii.empty()) append_branch(branches, bracket(ascii, false));
      if (atom.inverse) return invert(branches);
      // Overlapping members (e.g. [\d0]) must not create multiple paths
      // through a repetition. Test membership once, then consume one scalar.
      if (mixed) return "(?:(?=" + branches + ")" + scalar + ")";
      return branches;
    }

    inline std::string
    render(const piece& atom, pattern_dialect dialect) {
      if (atom.members.empty()) return atom.syntax;
      const auto& first = atom.members.front();
      if (!atom.inverse && atom.members.size() == 1 &&
          first.kind == set_kind::range && first.low == first.high &&
          first.low < 128)
        return literal(first.low, dialect) + atom.syntax;
      return (dialect == pattern_dialect::re2 ? re2_atom(atom)
                                              : byte_atom(atom)) +
             atom.syntax;
    }
  } // namespace pattern_detail

  inline pattern_dialect
  pattern_dialect_of(validation_engine engine) {
    return engine == validation_engine::re2 ? pattern_dialect::re2
                                            : pattern_dialect::std_regex;
  }

  inline std::string
  translate_checked(std::string_view pattern, pattern_dialect dialect) {
    std::string result;
    for (const auto& atom : pattern_detail::parser(pattern).parse()) {
      result += pattern_detail::render(atom, dialect);
      pattern_detail::check_size(result.size());
    }
    return result;
  }
} // namespace xb
