#include "schema_loader.hpp"

#include "suite/file_io.hpp"

#include <xb/schema_documents.hpp>

#include <utility>

namespace xb::xsts {

  compiled_documents
  compile_documents(const std::vector<std::filesystem::path>& documents) {
    schema_set schemas;
    add_schema_documents(documents, schemas);
    schemas.resolve();
    auto grammar = validation::grammar::compile(schemas);
    return {std::move(schemas), std::move(grammar)};
  }

  std::string
  whole_message(const std::exception& error) {
    return error.what();
  }

  // The exception guard of the schema load: a failure is a verdict.  The
  // parser, the resolver and the compiler of xb throw different exception
  // types for a schema that is not valid.  Until issue 37 of ISSUES.org
  // gives a type for an unsupported construct, each one gives invalid.
  load_outcome
  guarded_load(const std::vector<std::filesystem::path>& documents,
               const std::function<load_outcome(compiled_documents&)>& build,
               const failure_detail& describe_failure) {
    try {
      auto compiled = compile_documents(documents);
      return build(compiled);
    } catch (const unreadable_schema_file& e) {
      // The same detail as a file of the suite that the driver cannot read.
      return {{verdict::not_checked, suite::unreadable_message(e.path())},
              nullptr};
    } catch (const std::exception& e) {
      return {{verdict::invalid, describe_failure(e)}, nullptr};
    }
  }

} // namespace xb::xsts
