#include <xb/validation/validation_error.hpp>

#include <string>
#include <utility>

namespace xb::validation {

  namespace {

    std::string
    describe(const validation_error& error) {
      return "line " + std::to_string(error.line) + ", column " +
             std::to_string(error.column) + ", " + error.path + ": " +
             error.message;
    }

  } // namespace

  invalid_document::invalid_document(validation_error error)
      : std::runtime_error(describe(error)), error_(std::move(error)) {}

  const validation_error&
  invalid_document::error() const noexcept {
    return error_;
  }

  void
  throw_on_first_error::report(validation_error error) {
    throw invalid_document(std::move(error));
  }

  void
  collect_errors::report(validation_error error) {
    errors_.push_back(std::move(error));
  }

  const std::vector<validation_error>&
  collect_errors::errors() const noexcept {
    return errors_;
  }

} // namespace xb::validation
