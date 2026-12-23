#include "xb_processor.hpp"

#include "entity_reader.hpp"
#include <xb/validation/document_check.hpp>
#include <xb/validation/validator.hpp>

#include <xb/dtd_parser.hpp>
#include <xb/dtd_translator.hpp>
#include <xb/expat_reader.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>

#include <memory>
#include <optional>
#include <utility>

namespace xb::xmlconf_suite {

  namespace {

    // The steps of "xb validate" for a .dtd file (xb_commands.cpp).
    validation::grammar
    compile(const std::string& dtd_text) {
      dtd_parser parser;
      auto translated = dtd_translate(parser.parse(dtd_text));
      schema_set schemas;
      for (auto& s : translated.take_schemas())
        schemas.add(std::move(s));
      schemas.resolve();
      return validation::grammar::compile(schemas);
    }

  } // namespace

  check_outcome
  xb_processor::check_well_formed(const input& document) const {
    try {
      auto reader = read_input(document);
      while (reader.read()) {}
      return {verdict::valid, ""};
    } catch (const parse_limit_error& e) {
      return {verdict::not_checked, e.what()};
    } catch (const schema_input_error& e) {
      return {verdict::invalid, e.what()};
    } catch (const std::exception& e) {
      return {verdict::not_checked, e.what()};
    }
  }

  // The exception guard of the DTD load: the parser, the translator, the
  // resolver and the compiler of xb throw different exception types for a DTD
  // that is not valid or that uses an unsupported construct.  Each one gives
  // not_checked. Validation consumes the original reader events.
  check_outcome
  xb_processor::validate(const std::string& dtd, const input& document) const {
    std::optional<validation::grammar> grammar;
    try {
      grammar.emplace(compile(dtd));
    } catch (const std::exception& e) {
      return {verdict::not_checked,
              std::string("cannot read the DTD: ") + e.what()};
    }
    try {
      auto reader = read_input(document);
      validation::throw_on_first_error errors;
      validation::validate(reader, *grammar, errors);
      return {verdict::valid, {}};
    } catch (const validation::invalid_document& e) {
      return {verdict::invalid,
              validation::format_error_line("instance", e.error())};
    } catch (const std::exception& e) {
      return {verdict::not_checked,
              std::string("cannot read the document: ") + e.what()};
    }
  }

} // namespace xb::xmlconf_suite
