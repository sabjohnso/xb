#pragma once
/// @file
/// The load of the schema documents of one schema test that the two XSTS
/// processors share (xb_processor.hpp and codegen_processor.hpp): read the
/// documents, resolve the schema set and compile the validation grammar.  The
/// guard of the load is here too, so that the exceptions of xb become the
/// same verdicts in both processors (the library xb_xsts_xb).
///
/// Laws (unit/schema_loader_test.cpp checks them):
///   - compile_documents reads each document, and each document that an
///     include or an import names (schema_documents.hpp), resolves the
///     schemas and compiles the grammar.  It throws what xb throws.
///   - guarded_load gives the outcome of `build` for a schema that xb
///     compiles.
///   - guarded_load gives not_checked, with suite::unreadable_message, when
///     a schema document cannot be read.
///   - guarded_load gives invalid for each other std::exception of the read,
///     the resolve, the compile and `build`.  The detail is
///     `describe_failure` of the exception.  The default detail is what().
///   - guarded_load gives no schema for a verdict that is not valid, and it
///     does not throw a std::exception.

#include "processor.hpp"

#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>

#include <exception>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace xb::xsts {

  /// The schemas that a schema test names, and the grammar of the validator.
  struct compiled_documents {
    schema_set schemas;
    validation::grammar grammar;
  };

  compiled_documents
  compile_documents(const std::vector<std::filesystem::path>& documents);

  /// What a failure of the load says in the detail of the verdict.
  using failure_detail = std::function<std::string(const std::exception&)>;

  /// The detail is the message of the exception.
  std::string
  whole_message(const std::exception& error);

  /// Loads the documents, and gives the outcome that `build` makes from the
  /// compiled documents.  A failure is a verdict (see the laws above).
  load_outcome
  guarded_load(const std::vector<std::filesystem::path>& documents,
               const std::function<load_outcome(compiled_documents&)>& build,
               const failure_detail& describe_failure = whole_message);

} // namespace xb::xsts
