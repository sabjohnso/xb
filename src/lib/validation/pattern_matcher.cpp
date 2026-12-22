#include "pattern_matcher.hpp"

#include "../xsd_pattern.hpp"

#ifdef XB_HAS_RE2
#include <re2/re2.h>
#endif

#include <memory>
#include <regex>
#include <stdexcept>
#include <string>

namespace xb::validation::detail {

  namespace {

    // -- The engines

    class engine {
    public:
      virtual ~engine() = default;

      virtual bool
      matches(std::string_view text) const = 0;
    };

    class std_regex_engine final : public engine {
      std::regex compiled_;

    public:
      explicit std_regex_engine(const std::string& translated)
          : compiled_(translated, std::regex::ECMAScript) {}

      bool
      matches(std::string_view text) const override {
        return regex_full_match_or_false(compiled_, text);
      }
    };

#ifdef XB_HAS_RE2
    class re2_engine final : public engine {
      re2::RE2 compiled_;

      static re2::RE2::Options
      quiet_options() {
        re2::RE2::Options options;
        options.set_log_errors(false);
        return options;
      }

    public:
      explicit re2_engine(const std::string& translated)
          : compiled_(translated, quiet_options()) {}

      bool
      ok() const {
        return compiled_.ok();
      }

      const std::string&
      error() const {
        return compiled_.error();
      }

      bool
      matches(std::string_view text) const override {
        return re2::RE2::FullMatch(text, compiled_);
      }
    };
#endif

    // -- Compilation

    std::unique_ptr<const engine>
    compile_std_regex(const std::string& translated) {
      try {
        return std::make_unique<std_regex_engine>(translated);
      } catch (const std::regex_error& e) {
        throw std::invalid_argument(std::string("The pattern is not valid: ") +
                                    e.what());
      }
    }

    std::unique_ptr<const engine>
    compile_re2(const std::string& translated) {
#ifdef XB_HAS_RE2
      auto compiled = std::make_unique<re2_engine>(translated);
      if (compiled->ok()) {
        return compiled;
      } else {
        throw std::invalid_argument("The pattern is not valid: " +
                                    compiled->error());
      }
#else
      (void)translated;
      throw unsupported_schema("The RE2 engine is not available.");
#endif
    }

    std::unique_ptr<const engine>
    compile(std::string_view xsd_pattern, xb::validation_engine which) {
      const auto dialect = pattern_dialect_of(which);
      const auto translated = translate_checked(xsd_pattern, dialect);
      return dialect == pattern_dialect::re2 ? compile_re2(translated)
                                             : compile_std_regex(translated);
    }

  } // namespace

  // -- Public

  struct pattern_matcher::impl {
    std::unique_ptr<const engine> compiled;
  };

  pattern_matcher::pattern_matcher(std::string_view xsd_pattern,
                                   xb::validation_engine which)
      : source_(xsd_pattern), engine_(which),
        impl_(std::make_shared<const impl>(impl{compile(xsd_pattern, which)})) {
  }

  bool
  pattern_matcher::matches(std::string_view text) const {
    return impl_->compiled->matches(text);
  }

} // namespace xb::validation::detail
