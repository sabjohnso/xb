#include "xb_processor.hpp"

#include "file_io.hpp"

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>

#include <set>
#include <utility>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    bool
    is_file(const fs::path& path) {
      std::error_code ignored;
      return fs::is_regular_file(path, ignored);
    }

    // Reads schema documents and the documents that they include and
    // import into one schema_set.  Each file is read one time.
    class schema_loader {
    public:
      void
      add(const fs::path& path) {
        if (is_file(path)) {
          add_file(path);
        } else {
          throw unreadable_file(path);
        }
      }

      schema_set
      take() {
        return std::move(set_);
      }

    private:
      // `path` names a file.  The loader keeps its canonical path, so that
      // two paths of one file (for example in an include cycle) read it one
      // time.
      void
      add_file(const fs::path& path) {
        const auto canonical = fs::canonical(path);
        if (parsed_.insert(canonical).second) {
          expat_reader reader(read_file(canonical));
          auto parsed = schema_parser().parse(reader);
          add_dependencies(parsed, canonical.parent_path());
          set_.add(std::move(parsed));
        }
      }

      void
      add_dependencies(const schema& parsed, const fs::path& dir) {
        for (const auto& include : parsed.includes())
          add_if_file(dir / include.schema_location);
        for (const auto& import : parsed.imports())
          add_if_file(dir / import.schema_location);
      }

      // A location that is not a file on disk (an empty location gives the
      // directory) is ignored: see xb_processor.hpp.
      void
      add_if_file(const fs::path& path) {
        if (is_file(path)) add_file(path);
      }

      std::set<fs::path> parsed_;
      schema_set set_;
    };

    validation::grammar
    compile(const std::vector<fs::path>& documents) {
      schema_loader loader;
      for (const auto& document : documents)
        loader.add(document);
      auto schemas = loader.take();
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
    } catch (const unreadable_file& e) {
      return {{verdict::not_checked, e.what()}, nullptr};
    } catch (const std::exception& e) {
      return {{verdict::invalid, e.what()}, nullptr};
    }
  }

} // namespace xb::xsts
