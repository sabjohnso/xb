#include "xb_processor.hpp"

#include "schema_loader.hpp"
#include "suite/file_io.hpp"
#include "suite/grammar_check.hpp"

#include <memory>
#include <utility>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    class xb_loaded_schema final : public loaded_schema {
    public:
      explicit xb_loaded_schema(validation::grammar grammar)
          : grammar_(std::move(grammar)) {}

      // check_document is the exception guard of the validation, so the only
      // failure left is a file that cannot be read.
      check_outcome
      check(const fs::path& instance) const override {
        try {
          return suite::check_text(grammar_, instance.string(),
                                   suite::read_file(instance));
        } catch (const suite::unreadable_file& e) {
          return {verdict::not_checked, e.what()};
        }
      }

    private:
      validation::grammar grammar_;
    };

  } // namespace

  // The guard of the load is in schema_loader.hpp.
  load_outcome
  xb_processor::load(const std::vector<fs::path>& documents) const {
    return guarded_load(documents, [](compiled_documents& compiled) {
      return load_outcome{
          {verdict::valid, ""},
          std::make_unique<xb_loaded_schema>(std::move(compiled.grammar))};
    });
  }

} // namespace xb::xsts
