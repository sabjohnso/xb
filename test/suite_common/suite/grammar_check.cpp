#include "suite/grammar_check.hpp"

#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>

namespace xb::suite {

  // With a limit of one error, an invalid result has exactly one error
  // (document_check.hpp).
  check_outcome
  check_text(const validation::grammar& grammar, const std::string& name,
             const std::string& text, const malformed_policy& policy) {
    using validation::document_outcome;
    const auto result = validation::check_document(grammar, text, 1);
    if (result.outcome == document_outcome::valid) {
      return {verdict::valid, ""};
    } else if (result.outcome == document_outcome::invalid) {
      return {verdict::invalid,
              validation::format_error_line(name, result.errors.front())};
    } else {
      return {policy.not_well_formed_verdict,
              policy.not_well_formed_prefix + result.failure};
    }
  }

} // namespace xb::suite
