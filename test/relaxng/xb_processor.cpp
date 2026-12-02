#include "xb_processor.hpp"

#include "suite/file_io.hpp"
#include "suite/grammar_check.hpp"

#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_compact_writer.hpp>
#include <xb/rng_parser.hpp>
#include <xb/rng_simplify.hpp>
#include <xb/rng_translator.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/document_check.hpp>
#include <xb/validation/grammar.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace xb::relaxng_suite {

  namespace {

    namespace fs = std::filesystem;

    rng::pattern
    parse_xml(const std::string& schema_text) {
      expat_reader reader(schema_text);
      rng_xml_parser parser;
      return parser.parse(reader);
    }

    // The steps of "xb validate" after the parser (xb_commands.cpp).
    validation::grammar
    compile_pattern(rng::pattern pattern) {
      auto simplified = rng_simplify(std::move(pattern));
      auto translated = rng_translate(simplified);
      schema_set schemas;
      for (auto& s : translated.take_schemas())
        schemas.add(std::move(s));
      schemas.resolve();
      return validation::grammar::compile(schemas);
    }

    validation::grammar
    compile(const std::string& schema_text) {
      return compile_pattern(parse_xml(schema_text));
    }

    // The pattern of a schema that goes through the compact syntax.  The
    // first read is the XML parser: its errors are errors of the schema.
    // The write and the second read are the round trip.
    struct round_trip_error : std::runtime_error {
      using std::runtime_error::runtime_error;
    };

    rng::pattern
    through_compact_syntax(const std::string& schema_text,
                           const compact_text_filter& between) {
      auto original = parse_xml(schema_text);
      try {
        rng_compact_parser parser;
        return parser.parse(between(rng_compact_write(original, 2)));
      } catch (const std::exception& e) { throw round_trip_error(e.what()); }
    }

    class xb_loaded_schema final : public loaded_schema {
    public:
      explicit xb_loaded_schema(validation::grammar grammar)
          : grammar_(std::move(grammar)) {}

      // check_document is the exception guard of the validation.
      check_outcome
      check(const std::string& document) const override {
        return suite::check_text(grammar_, "instance", document);
      }

    private:
      validation::grammar grammar_;
    };

    bool
    is_readable(const fs::path& file) {
      return fs::is_regular_file(file);
    }

    bool
    starts_with(const std::string& text, const std::string& prefix) {
      return text.rfind(prefix, 0) == 0;
    }

    constexpr const char* relaxng_namespace =
        "http://relaxng.org/ns/structure/1.0";

    // True when the schema has an externalRef or an include element of
    // RELAX NG.  A text that is not well-formed has none.
    bool
    uses_other_files(const std::string& schema_text) {
      try {
        expat_reader reader(schema_text);
        while (reader.read()) {
          const auto& name = reader.name();
          if (reader.node_type() == xml_node_type::start_element &&
              name.namespace_uri() == relaxng_namespace &&
              (name.local_name() == "externalRef" ||
               name.local_name() == "include"))
            return true;
        }
        return false;
      } catch (const std::exception&) { return false; }
    }

    load_outcome
    load_text(const std::string& schema_text,
              const compact_text_filter* between) {
      if (uses_other_files(schema_text)) {
        return {{verdict::not_checked,
                 "xb does not read the files of externalRef and include "
                 "(ISSUES.org, issue 57)"},
                nullptr};
      } else {
        auto grammar =
            between != nullptr
                ? compile_pattern(through_compact_syntax(schema_text, *between))
                : compile(schema_text);
        return {{verdict::valid, ""},
                std::make_unique<xb_loaded_schema>(std::move(grammar))};
      }
    }

    load_outcome
    load_file(const fs::path& schema_file, const compact_text_filter* between) {
      if (is_readable(schema_file)) {
        try {
          return load_text(suite::read_file(schema_file), between);
        } catch (const round_trip_error& e) {
          return compact_round_trip_failure(e);
        } catch (const std::exception& e) { return load_failure(e); }
      } else {
        return {{verdict::not_checked, "cannot read " + schema_file.string()},
                nullptr};
      }
    }

  } // namespace

  std::string
  compact_syntax_of(const std::string& schema_xml) {
    return rng_compact_write(parse_xml(schema_xml), 2);
  }

  load_outcome
  compact_round_trip_failure(const std::exception& error) {
    return {{verdict::invalid,
             std::string("compact syntax round trip: ") + error.what()},
            nullptr};
  }

  bool
  is_schema_error(const std::exception& error) {
    const auto* runtime = dynamic_cast<const std::runtime_error*>(&error);
    if (runtime != nullptr) {
      const std::string message = runtime->what();
      return starts_with(message, "XML parse error") ||
             starts_with(message, "rng_parser: ") ||
             starts_with(message, "schema_set: unresolved");
    } else {
      return false;
    }
  }

  load_outcome
  load_failure(const std::exception& error) {
    if (is_schema_error(error)) {
      return {{verdict::invalid, error.what()}, nullptr};
    } else {
      return {{verdict::not_checked,
               std::string("xb cannot load the schema: ") + error.what()},
              nullptr};
    }
  }

  // The exception guard of the schema load: a failure is a verdict.  The
  // parser, the simplifier, the translator, the resolver and the compiler of
  // xb throw the same exception types for a schema that is not valid and for
  // a construct that they do not support, so load_failure reads the message.
  load_outcome
  xb_processor::load(const fs::path& schema_file) const {
    return load_file(schema_file, nullptr);
  }

  xb_compact_processor::xb_compact_processor()
      : between_([](std::string text) { return text; }) {}

  xb_compact_processor::xb_compact_processor(compact_text_filter between)
      : between_(std::move(between)) {}

  load_outcome
  xb_compact_processor::load(const fs::path& schema_file) const {
    return load_file(schema_file, &between_);
  }

} // namespace xb::relaxng_suite
