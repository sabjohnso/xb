#include "xb_processor.hpp"

#include "entity_reader.hpp"
#include <xb/validation/document_check.hpp>
#include <xb/validation/validator.hpp>

#include <xb/dtd_translator.hpp>
#include <xb/expat_reader.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>

#include <optional>

namespace xb::xmlconf_suite {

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

  // A declaration VC establishes invalidity only for a well-formed
  // document. Other load failures retain their phase for the fallback.
  check_outcome
  xb_processor::validate(const std::string& dtd, const input& document) const {
    std::optional<validation::grammar> grammar;
    std::string phase = "parse";

    try {
      auto model = read_subset(document, dtd);
      phase = "translate";
      auto translated = dtd_translate(model);
      phase = "compile";
      grammar.emplace(validation::grammar::compile(translated));
    } catch (const dtd_validity_error& e) {
      auto syntax = check_well_formed(document);
      if (syntax.result == verdict::valid) return {verdict::invalid, e.what()};
      return {verdict::not_checked,
              "cannot read the document: " + syntax.detail};
    } catch (const std::exception& e) {
      return {verdict::not_checked,
              "cannot read the DTD: " + phase + ": " + e.what()};
    }
    try {
      auto reader = read_instance(document, *grammar);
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
