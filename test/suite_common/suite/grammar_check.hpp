#pragma once
/// @file
/// The verdict of the validator of xb on the text of one document.  The
/// processors of the three suite drivers share it (the library
/// xb_suite_grammar, the only library of the suite code that knows the
/// validator).
///
/// Laws (unit/grammar_check_test.cpp checks them):
///   - valid, with an empty detail, when check_document accepts the text.
///   - invalid, with the line of the first error as the detail, when the
///     text is well-formed and not valid.  The line is
///     validation::format_error_line with `name` as the document.
///   - When the text is not well-formed, the verdict is
///     policy.not_well_formed_verdict, and the detail is
///     policy.not_well_formed_prefix and the reason of the reader.  The
///     default policy is invalid with "not well-formed: ".
///   - The function does not read a file.

#include "suite/result.hpp"

#include <string>

namespace xb::validation {
  class grammar;
}

namespace xb::suite {

  /// What a document that is not well-formed gives.  The XSTS and the RELAX
  /// NG runs refuse it (invalid).  A processor that cannot read a document
  /// that the suite says is well-formed can say not_checked.
  struct malformed_policy {
    verdict not_well_formed_verdict = verdict::invalid;
    std::string not_well_formed_prefix = "not well-formed: ";
  };

  check_outcome
  check_text(const validation::grammar& grammar, const std::string& name,
             const std::string& text, const malformed_policy& policy = {});

} // namespace xb::suite
