#pragma once

// The pattern facet of the simple-type checker (internal header).
//
// A pattern_matcher holds one compiled XSD regular expression.  An XSD
// pattern is anchored: it must match the whole text.
//
// Laws:
//   - matches(x) holds exactly when the whole text x is in the language of
//     the pattern.
//   - A failure of the engine (for example, std::regex that throws
//     std::regex_error because its matcher is too complex or too deep) gives
//     false and never an exception.  The validator fails closed: a value
//     that the engine cannot check is not valid.
//   - A copy shares the compiled pattern with the original.
//
// Known gap: the std_regex engine is for trusted documents only.  With
// libstdc++, std::regex does not throw at match time.  A long text and a
// pattern with a deep repetition can use all the stack, and a pattern with
// nested repetition takes exponential time.  A limit on the length of the
// text would not close the second gap, so the library has no such limit.
// The default engine is RE2, which has linear time and no recursion.
//
// The std_regex engine reads bytes, and its classes cover ASCII only.  The
// header of the translation (../xsd_pattern.hpp) lists what it cannot
// express.

#include <xb/naming.hpp>

#include <memory>
#include <regex>
#include <string_view>

namespace xb::validation::detail {

  /// Whole-text match with a std::regex.  A std::regex_error of the matcher
  /// gives false.  (A template over the traits, so that a test can use traits
  /// that throw.)
  template <typename Traits>
  bool
  regex_full_match_or_false(const std::basic_regex<char, Traits>& compiled,
                            std::string_view text) {
    try {
      return std::regex_match(text.begin(), text.end(), compiled);
    } catch (const std::regex_error&) { return false; }
  }

  class pattern_matcher {
  public:
    struct impl;

    /// Compiles xsd_pattern with the engine.  Throws std::invalid_argument
    /// when the pattern is not valid for the engine, or when the engine is
    /// not available in this build.
    pattern_matcher(std::string_view xsd_pattern, xb::validation_engine engine);

    bool
    matches(std::string_view text) const;

  private:
    friend class table_stream;
    pattern_matcher() = default;
    std::string source_;
    xb::validation_engine engine_{};
    std::shared_ptr<const impl> impl_;
  };

} // namespace xb::validation::detail
