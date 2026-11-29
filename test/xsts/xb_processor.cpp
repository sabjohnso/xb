#include "xb_processor.hpp"

#include "file_io.hpp"

#include <xb/schema_documents.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>

#include <utility>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    validation::grammar
    compile(const std::vector<fs::path>& documents) {
      schema_set schemas;
      add_schema_documents(documents, schemas);
      schemas.resolve();
      return validation::grammar::compile(schemas);
    }

    // With a limit of one error, an invalid result has exactly one error
    // (document_check.hpp).
    check_outcome
    outcome_of(const fs::path& instance,
               const validation::document_result& result) {
      using validation::document_outcome;
      switch (result.outcome) {
        case document_outcome::valid:
          return {verdict::valid, ""};
        case document_outcome::invalid:
          return {verdict::invalid,
                  validation::format_error_line(instance.string(),
                                                result.errors.front())};
        case document_outcome::not_well_formed:
          return {verdict::invalid, "not well-formed: " + result.failure};
      }
      // The switch covers each outcome.  The return is for compilers that
      // warn about the end of a non-void function.
      return {verdict::not_checked, "unknown outcome"};
    }

    class xb_loaded_schema final : public loaded_schema {
    public:
      explicit xb_loaded_schema(validation::grammar grammar)
          : grammar_(std::move(grammar)) {}

      // check_document is the exception guard of the validation, so the only
      // failure left is a file that cannot be read.
      check_outcome
      check(const fs::path& instance) const override {
        try {
          return outcome_of(instance, validation::check_document(
                                          grammar_, read_file(instance), 1));
        } catch (const unreadable_file& e) {
          return {verdict::not_checked, e.what()};
        }
      }

    private:
      validation::grammar grammar_;
    };

  } // namespace

  configuration
  xb_configuration() {
    return configuration{{"1.1"}, {"accepted", "stable"}};
  }

  // The exception guard of the schema load: a failure is a verdict.  The
  // parser, the resolver and the compiler of xb throw different exception
  // types for a schema that is not valid.  Until issue 37 of ISSUES.org
  // gives a type for an unsupported construct, each one gives invalid.
  load_outcome
  xb_processor::load(const std::vector<fs::path>& documents) const {
    try {
      return {{verdict::valid, ""},
              std::make_unique<xb_loaded_schema>(compile(documents))};
    } catch (const unreadable_schema_file& e) {
      // The same detail as a file of the suite that the driver cannot read.
      return {{verdict::not_checked, unreadable_message(e.path())}, nullptr};
    } catch (const std::exception& e) {
      return {{verdict::invalid, e.what()}, nullptr};
    }
  }

} // namespace xb::xsts
