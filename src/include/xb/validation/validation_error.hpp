#pragma once

/// @file
/// The error types of the validator.
///
/// A validation_error says what is wrong and where.  The validator gives
/// each error to an error_sink.  The sink decides what happens next.
///
/// Laws (in the xb source tree,
/// test/unit/validation_validating_reader_test.cpp checks them):
///   - validation_error is a value.  Two errors are equal when all four
///     fields are equal.
///   - throw_on_first_error::report(e) throws an invalid_document x with
///     x.error() == e.  It never returns.
///   - collect_errors::report(e) appends e.  errors() holds all reported
///     errors in the order of the reports.
///   - invalid_document::what() contains the line, the column, the path and
///     the message of its error.

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace xb::validation {

  /// One problem in a document.
  struct validation_error {
    std::size_t line = 0;   ///< 1-based, from xml_reader::line().
    std::size_t column = 0; ///< 0-based, from xml_reader::column().
    std::string path;       ///< For example "/order/item[2]/@id".
    std::string message;    ///< Text for a person.

    bool
    operator==(const validation_error&) const = default;
  };

  /// Receives each error that the validator finds.
  class error_sink {
  public:
    virtual ~error_sink() = default;

    virtual void
    report(validation_error error) = 0;
  };

  /// The exception that throw_on_first_error throws.
  class invalid_document : public std::runtime_error {
  public:
    explicit invalid_document(validation_error error);

    const validation_error&
    error() const noexcept;

  private:
    validation_error error_;
  };

  /// Stops the validation at the first error.
  class throw_on_first_error final : public error_sink {
  public:
    [[noreturn]] void
    report(validation_error error) override;
  };

  /// Keeps all errors, so that the validation continues after an error.
  class collect_errors final : public error_sink {
  public:
    void
    report(validation_error error) override;

    const std::vector<validation_error>&
    errors() const noexcept;

  private:
    std::vector<validation_error> errors_;
  };

} // namespace xb::validation
