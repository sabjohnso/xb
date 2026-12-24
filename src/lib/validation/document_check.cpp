#include "../dtd_instance.hpp"
#include <xb/validation/document_check.hpp>

#include <xb/expat_reader.hpp>
#include <xb/validation/validator.hpp>

#include <algorithm>
#include <exception>
#include <utility>

namespace xb::validation {

  namespace {

    // Thrown by limited_errors to stop the validation.  It does not leave
    // this file.
    struct error_limit_reached {};

    // Keeps the first `limit` errors.  The next error is dropped, and it
    // stops the validation.  The sink remembers that it dropped an error.
    class limited_errors final : public error_sink {
    public:
      explicit limited_errors(std::optional<std::size_t> limit)
          : limit_(limit) {}

      void
      report(validation_error error) override {
        if (!limit_ || errors_.size() < *limit_) {
          errors_.push_back(std::move(error));
        } else {
          dropped_ = true;
          throw error_limit_reached{};
        }
      }

      // True when the document has at least one error.
      bool
      has_error() const {
        return dropped_ || !errors_.empty();
      }

      std::vector<validation_error>
      take() {
        return std::move(errors_);
      }

    private:
      std::optional<std::size_t> limit_;
      std::vector<validation_error> errors_;
      bool dropped_ = false;
    };

    document_result
    not_well_formed(std::string failure) {
      document_result result;
      result.outcome = document_outcome::not_well_formed;
      result.failure = std::move(failure);
      return result;
    }

    document_result
    validated(bool has_error, std::vector<validation_error> errors) {
      document_result result;
      result.outcome =
          has_error ? document_outcome::invalid : document_outcome::valid;
      result.errors = std::move(errors);
      return result;
    }

    document_result
    validate_events(xml_reader& reader, const grammar& g,
                    std::optional<std::size_t> max_errors) {
      limited_errors sink(max_errors);
      try {
        validate(reader, g, sink);
      } catch (const error_limit_reached&) {
        // The sink holds the errors up to the limit.
      }
      const bool has_error = sink.has_error();
      return validated(has_error, sink.take());
    }

    // The reader parses the whole text when it is made.
    std::optional<expat_reader>
    parse(std::string_view xml, std::string& failure) {
      try {
        return expat_reader(xml);
      } catch (const std::exception& e) {
        failure = e.what();
        return std::nullopt;
      }
    }

    std::string
    one_line(std::string_view text) {
      std::string line(text);
      std::replace_if(
          line.begin(), line.end(),
          [](char c) { return c == '\n' || c == '\r' || c == '\t'; }, ' ');
      return line;
    }

  } // namespace

  document_result
  check_document(const grammar& g, std::string_view xml,
                 std::optional<std::size_t> max_errors) {
    std::string failure;
    auto reader = parse(xml, failure);
    if (reader) {
      const auto& compiled = detail::grammar_access::compiled(g);
      if (!compiled.dtd_elements.empty() &&
          compiled.dtd_elements.size() == compiled.global_elements.size()) {
        reader.reset();
        try {
          auto lexical =
              xb::detail::expat::dtd_instance{}.parse_instance(xml, g);
          return validate_events(lexical, g, max_errors);
        } catch (const invalid_document& e) {
          std::vector<validation_error> errors;
          if (!max_errors || *max_errors) errors.push_back(e.error());
          return validated(true, std::move(errors));
        } catch (const schema_input_error& e) {
          return not_well_formed(e.what());
        }
      }
      return validate_events(*reader, g, max_errors);
    } else {
      return not_well_formed(std::move(failure));
    }
  }

  std::string
  format_error_line(std::string_view document, const validation_error& error) {
    std::string line(document);
    line += ':';
    line += std::to_string(error.line);
    line += ':';
    // The column of the error is 0-based; editors count from 1.
    line += std::to_string(error.column + 1);
    line += ": ";
    line += one_line(error.path);
    line += ": ";
    line += one_line(error.message);
    return line;
  }

} // namespace xb::validation
