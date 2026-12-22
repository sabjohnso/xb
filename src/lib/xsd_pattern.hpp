#pragma once

// The translation of XSD patterns for the regular-expression engines
// (internal header).  The code generator and the validator share it.
//
// An XSD pattern has the meaning of a whole-text match.  Several points of its
// syntax differ from the syntax of the engines, and the translation changes
// them:
//   - The dot matches each character except the line feed and the
//     carriage return.
//   - The characters ^ and $ outside a character class are ordinary
//     characters.  The engines read them as anchors.
//   - \d is the class of the decimal digits (the category Nd), and \w is
//     each character that is not in the categories P (punctuation), Z
//     (separator) and C (other).  \D and \W are their complements.
//   - \i and \c are the XML name-start characters and the XML name
//     characters of XML 1.0 (fifth edition), with the colon.  \I and \C are
//     their complements.
//   - \s is the tab, the line feed, the carriage return and the space.  The
//     engines also read the form feed (and the vertical tab) as white space.
//     \S is the complement of \s.
//
// Laws:
//   - The translation changes only the escapes and the characters above.
//     An escape pair (a backslash and the next character) that the
//     translation does not know stays as it is.  A backslash at the end of
//     the pattern stays.
//   - A character class of the pattern stays a character class: the XSD
//     classes become the content of the class when they are inside one.
//     One exception: in the re2 dialect, a class with \W becomes an
//     alternative, because RE2 has no class for the unassigned code points.
//     The translation throws std::invalid_argument for a negated class that
//     has \W and other items.
//   - Unicode block escapes expand to ranges for RE2.
//   - The subtraction of a character class ("[a-z-[aeiou]]") is not
//     refused by the engines, so uses_class_subtraction() finds it, and the
//     validator refuses the pattern with a message.
//
// The dialects:
//   - re2: RE2 reads UTF-8 and has the Unicode categories, so \d, \w, \i
//     and \c have their full meaning.
//   - std_regex: std::regex reads bytes and has no Unicode categories.  The
//     classes cover the ASCII characters only: a byte of a multi-byte
//     character is not in \d, \w, \i or \c, and it is in \D, \W, \I and \C
//     outside a character class.  The dot matches one byte.  The following
//     constructs of XSD stay outside this dialect: the categories and the
//     blocks (\p{L}, \p{IsGreek}), and the subtraction of a character class.
//     The engine refuses them when it compiles the pattern, or (for the
//     subtraction) reads them in another way: see the test of the
//     std_regex engine.

#include <xb/naming.hpp>

#include "unicode_blocks.hpp"
#include "xml_name_ranges.hpp"
#include <algorithm>
#include <xb/schema_error.hpp>

#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xb {

  enum class pattern_dialect { re2, std_regex };

  // The interface.  The definitions are at the end of the file, after the
  // details that they use.

  /// Translate an XSD pattern for the engine of the dialect.
  inline std::string
  translate_xsd_pattern(std::string_view xsd_pattern, pattern_dialect dialect);

  /// The dialect that the engine reads.
  inline pattern_dialect
  pattern_dialect_of(validation_engine engine);

  /// translate_xsd_pattern() for a pattern that has no subtraction of a
  /// character class.  The code generator and the validator use this
  /// function, so that both give the same refusal.
  /// @throws std::invalid_argument for a pattern with a subtraction (see
  ///         uses_class_subtraction()), with one message for each dialect.
  inline std::string
  translate_checked(std::string_view xsd_pattern, pattern_dialect dialect);

  /// True when the pattern has the subtraction of a character class
  /// ("[a-z-[aeiou]]").  Neither dialect can express it, and the engines do
  /// not refuse it: RE2 and std::regex read "[a-z-[aeiou]" as a class and
  /// "]" as a character.  A consumer that compiles the pattern must refuse it.
  inline bool
  uses_class_subtraction(std::string_view xsd_pattern);

  namespace pattern_detail {

    using xml_name_ranges::code_range;

    // -- The tables.  Each table is sorted and has no overlap.  The tables
    //    of \i and \c are the XML name tables (xml_name_ranges.hpp).

    inline constexpr const auto& name_start_ranges =
        xml_name_ranges::name_start_ranges;
    inline constexpr const auto& name_ranges =
        xml_name_ranges::name_char_ranges;

    // The ASCII characters of the categories other than P, Z and C.
    inline constexpr std::array<code_range, 9> ascii_word_ranges = {{
        {0x24, 0x24},
        {0x2B, 0x2B},
        {0x30, 0x39},
        {0x3C, 0x3E},
        {0x41, 0x5A},
        {0x5E, 0x5E},
        {0x60, 0x7A},
        {0x7C, 0x7C},
        {0x7E, 0x7E},
    }};

    inline constexpr std::array<code_range, 1> ascii_digit_ranges = {{
        {0x30, 0x39},
    }};

    // The XSD white space: the tab, the line feed, the carriage return and
    // the space.
    inline constexpr std::array<code_range, 3> space_ranges = {{
        {0x09, 0x0A},
        {0x0D, 0x0D},
        {0x20, 0x20},
    }};

    inline constexpr char32_t last_ascii = 0x7F;
    inline constexpr char32_t last_code_point = 0x10FFFF;
    inline constexpr code_range surrogates = {0xD800, 0xDFFF};

    // -- Ranges

    // The part of a range at or below the limit.
    inline std::vector<code_range>
    clipped(std::span<const code_range> ranges, char32_t limit) {
      std::vector<code_range> out;
      for (const auto& r : ranges) {
        if (r.low <= limit) {
          out.push_back({r.low, r.high < limit ? r.high : limit});
        }
      }
      return out;
    }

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
    // digits only, and its ranges stop at the ASCII characters.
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

    // -- The classes: the content of a character class for a letter

    inline char32_t
    limit_of(pattern_dialect dialect) {
      return dialect == pattern_dialect::re2 ? last_code_point : last_ascii;
    }

    inline std::string
    ranges_content(std::span<const code_range> ranges, bool negated,
                   pattern_dialect dialect) {
      const auto limit = limit_of(dialect);
      const auto positive = clipped(ranges, limit);
      return class_content(negated ? complement(positive, limit) : positive,
                           dialect);
    }

    // \d and \D in a character class.
    inline std::string
    digit_content(bool negated, pattern_dialect dialect) {
      if (dialect == pattern_dialect::re2) {
        return negated ? "\\P{Nd}" : "\\p{Nd}";
      } else {
        return ranges_content(ascii_digit_ranges, negated, dialect);
      }
    }

    // The content of the RE2 class \w.  (RE2 has no class for the code points
    // that no category has, so \W is the negation of this content and not a
    // union of the categories P, Z and C.)
    inline constexpr std::string_view re2_word_content =
        "\\p{L}\\p{M}\\p{N}\\p{S}";

    // \w and \W in a character class.  In the re2 dialect, the translator
    // does not ask for \W: it rewrites the class (see end_class).
    inline std::string
    word_content(bool negated, pattern_dialect dialect) {
      if (dialect == pattern_dialect::re2) {
        return std::string(re2_word_content);
      } else {
        return ranges_content(ascii_word_ranges, negated, dialect);
      }
    }

    // \s and \S in a character class.
    inline std::string
    space_content(bool negated, pattern_dialect dialect) {
      return ranges_content(space_ranges, negated, dialect);
    }

    // The letters \d \w \i \c \s with the class that each stands for, and
    // the letter of its complement.
    inline bool
    is_class_letter(char letter) {
      constexpr std::string_view letters = "dDwWiIcCsS";
      return letters.find(letter) != std::string_view::npos;
    }

    inline bool
    is_negated_letter(char letter) {
      return letter >= 'A' && letter <= 'Z';
    }

    inline std::string
    class_letter_content(char letter, bool negated, pattern_dialect dialect) {
      switch (letter) {
        case 'd':
          return digit_content(negated, dialect);
        case 'w':
          return word_content(negated, dialect);
        case 's':
          return space_content(negated, dialect);
        case 'i':
          return ranges_content(name_start_ranges, negated, dialect);
        default:
          return ranges_content(name_ranges, negated, dialect);
      }
    }

    inline char
    lower_of(char letter) {
      return static_cast<char>(letter | 0x20);
    }

    // The text for \d, \D and so on, inside or outside a character class.
    inline std::string
    class_escape(char letter, bool in_class, pattern_dialect dialect) {
      const bool negated = is_negated_letter(letter);
      const char lower = lower_of(letter);
      if (in_class) {
        return class_letter_content(lower, negated, dialect);
      } else if (negated) {
        return "[^" + class_letter_content(lower, false, dialect) + "]";
      } else {
        return "[" + class_letter_content(lower, false, dialect) + "]";
      }
    }

    // -- The scan of the pattern

    class translator {
      std::string_view in_;
      pattern_dialect dialect_;
      std::string out_;
      std::size_t at_ = 0;
      bool in_class_ = false;
      bool has_subtraction_ = false;
      // The class that the scan is in.
      std::size_t class_start_ = 0; // the place of its '[' in out_
      bool class_negated_ = false;
      bool class_has_word_complement_ = false; // RE2: \W in the class

      bool
      escape_pair_follows() const {
        return in_[at_] == '\\' && at_ + 1 < in_.size();
      }

      // RE2 cannot say "the categories P, Z, C and the unassigned code
      // points" in a class.  The translator holds \W back until the class
      // ends.
      bool
      holds_back_until_class_end(char letter) const {
        return in_class_ && dialect_ == pattern_dialect::re2 && letter == 'W';
      }

      void
      take_block(bool inverse) {
        const auto start = at_ + 5; // after the opening escape and Is
        const auto end = in_.find('}', start);
        const auto name = in_.substr(start, end - start);
        const auto* entry =
            std::ranges::lower_bound(blocks, name, {}, &unicode_block::name);
        if (end == in_.npos || entry == std::end(blocks) || entry->name != name)
          throw std::invalid_argument("Unknown Unicode block: " +
                                      std::string(name));
        if (dialect_ != pattern_dialect::re2)
          throw unsupported_schema("Unicode block escapes require RE2.");
        if (!in_class_) out_ += '[';
        out_ += ranges_content(std::span(&entry->range, 1), inverse, dialect_);
        if (!in_class_) out_ += ']';
        at_ = end + 1;
      }

      void
      take_escape_pair() {
        const char next = in_[at_ + 1];
        if ((next == 'p' || next == 'P') &&
            in_.substr(at_ + 2).starts_with("{Is")) {
          take_block(next == 'P');
          return;
        } else if (holds_back_until_class_end(next)) {
          class_has_word_complement_ = true;
        } else if (is_class_letter(next)) {
          out_ += class_escape(next, in_class_, dialect_);
        } else {
          out_ += '\\';
          out_ += next;
        }
        at_ += 2;
      }

      void
      take_class_start() {
        in_class_ = true;
        class_start_ = out_.size();
        class_negated_ = false;
        class_has_word_complement_ = false;
        out_ += '[';
        ++at_;
        if (at_ < in_.size() && in_[at_] == '^') {
          class_negated_ = true;
          out_ += '^';
          ++at_;
        }
      }

      // The end of a class.  A class with \W (RE2) becomes an alternative:
      // [rest\W] is (?:[rest]|[^\w-content]).  The negated class [^\W] is
      // \w.  The negated class [^rest\W] needs an intersection, which RE2
      // does not have, so the pattern is refused.
      void
      end_class() {
        in_class_ = false;
        if (!class_has_word_complement_) {
          out_ += ']';
        } else {
          rewrite_class_with_word_complement();
        }
      }

      void
      rewrite_class_with_word_complement() {
        const std::size_t content_at = class_start_ + (class_negated_ ? 2 : 1);
        const std::string rest = out_.substr(content_at);
        const std::string word(re2_word_content);
        if (!class_negated_) {
          out_.resize(class_start_);
          out_ += "(?:" + (rest.empty() ? "" : "[" + rest + "]|") + "[^" +
                  word + "])";
        } else if (rest.empty()) {
          out_.resize(class_start_);
          out_ += "[" + word + "]";
        } else {
          throw unsupported_schema(
              "The pattern is not valid: a negated character class with \\W "
              "and other items is not supported.");
        }
      }

      // The text for a character outside a character class.
      static std::string
      outside_class_text(char c) {
        if (c == '.') {
          return "[^\\n\\r]";
        } else if (c == '^' || c == '$') {
          return std::string("\\") + c;
        } else {
          return std::string(1, c);
        }
      }

      void
      take_plain_character() {
        const char c = in_[at_];
        if (in_class_) {
          // A '[' in a class is the start of a subtraction: "[a-z-[aeiou]]".
          has_subtraction_ = has_subtraction_ || c == '[';
          if (c == ']') {
            end_class();
          } else {
            out_ += c;
          }
          ++at_;
        } else if (c == '[') {
          take_class_start();
        } else {
          out_ += outside_class_text(c);
          ++at_;
        }
      }

    public:
      translator(std::string_view in, pattern_dialect dialect)
          : in_(in), dialect_(dialect) {
        out_.reserve(in.size() + 8);
      }

      std::string
      run() {
        while (at_ < in_.size()) {
          if (escape_pair_follows()) {
            take_escape_pair();
          } else {
            take_plain_character();
          }
        }
        return std::move(out_);
      }

      // True after run() when a character class has a subtraction.
      bool
      has_subtraction() const {
        return has_subtraction_;
      }
    };

  } // namespace pattern_detail

  inline bool
  uses_class_subtraction(std::string_view xsd_pattern) {
    pattern_detail::translator scan(xsd_pattern, pattern_dialect::re2);
    scan.run();
    return scan.has_subtraction();
  }

  inline std::string
  translate_xsd_pattern(std::string_view xsd_pattern, pattern_dialect dialect) {
    return pattern_detail::translator(xsd_pattern, dialect).run();
  }

  inline pattern_dialect
  pattern_dialect_of(validation_engine engine) {
    return engine == validation_engine::re2 ? pattern_dialect::re2
                                            : pattern_dialect::std_regex;
  }

  inline std::string
  translate_checked(std::string_view xsd_pattern, pattern_dialect dialect) {
    if (!uses_class_subtraction(xsd_pattern)) {
      return translate_xsd_pattern(xsd_pattern, dialect);
    } else {
      throw unsupported_schema(
          "The pattern '" + std::string(xsd_pattern) +
          "' is not valid: the subtraction of a character class is not "
          "supported.");
    }
  }

} // namespace xb
