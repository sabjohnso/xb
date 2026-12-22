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

  // Only known input failures establish invalidity. Unexpected exceptions
  // must escape so a broken processor cannot pass an invalid-schema test.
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
    } catch (const unsupported_schema& e) {
      return {{verdict::not_checked,
               std::string("unsupported schema: ") + e.what()},
              nullptr};
    } catch (const schema_input_error& e) {
      return {{verdict::invalid, describe_failure(e)}, nullptr};
    } catch (const std::invalid_argument& e) {
      return {{verdict::invalid, describe_failure(e)}, nullptr};
    }
  }

} // namespace xb::xsts
