#pragma once

/// @file
/// Checks one XML document text against a grammar.  The command
/// "xb validate" uses it.
///
/// check_document is the exception guard at the library boundary.  It turns
/// an XML document that is not well-formed into a value of the result.
///
/// Laws (in the xb source tree, test/unit/validation_document_check_test.cpp
/// checks them):
///   - A document that is not well-formed gives the outcome not_well_formed,
///     a non-empty failure text, and no errors.
///   - Otherwise the errors are the errors that a collect_errors sink gets
///     from validate() over an expat_reader of the same text.
///   - With a limit n, errors holds the first n of these errors, in the same
///     order.  The validation stops after the n-th error.
///   - The limit is finite by default (default_max_errors).  A document can
///     have an error for each element, and each error holds a path, so a
///     validation without a limit can use much time and memory.  The caller
///     must ask for no limit: pass std::nullopt.
///   - The outcome is invalid when the document has at least one error, also
///     when the limit is 0 and errors is empty.  Otherwise it is valid.
///   - format_error_line gives one line, without a line break.  It is
///     "<document>:<line>:<column>: <path>: <message>".  The column of the
///     line is error.column + 1: validation_error keeps the 0-based column
///     of xml_reader, and the line shows it 1-based, as compilers and
///     editors count columns.
///   - An error for an attribute has the position of its element (expat
///     gives no position for an attribute).
///
/// Cost.  A path in an error has at most 2 * 8 + 1 steps (see validator.hpp),
/// so the size of an error does not depend on the depth of the document.

#include <xb/validation/grammar.hpp>
#include <xb/validation/validation_error.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xb::validation {

  enum class document_outcome { valid, invalid, not_well_formed };

  /// The result of check_document.
  struct document_result {
    document_outcome outcome = document_outcome::valid;
    std::vector<validation_error> errors; ///< Empty unless outcome is invalid.
    std::string failure; ///< The parser message when not_well_formed.
  };

  /// The number of errors that check_document collects when the caller gives
  /// no limit.
  inline constexpr std::size_t default_max_errors = 100;

  /// Validates the text `xml`.  `max_errors` is the largest number of errors
  /// to collect.  std::nullopt means no limit: use it only for a document
  /// that you trust, or when the cost is acceptable.
  document_result
  check_document(const grammar& g, std::string_view xml,
                 std::optional<std::size_t> max_errors = default_max_errors);

  /// Formats one error as one line.  A line break or a tab in the path or in
  /// the message becomes a space.  The `document` name is used as it is.
  std::string
  format_error_line(std::string_view document, const validation_error& error);

} // namespace xb::validation
