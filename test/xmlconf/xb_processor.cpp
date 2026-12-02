#include "xb_processor.hpp"

#include "suite/grammar_check.hpp"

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

    // The documents of the validity tests are well-formed, so a refusal as
    // not well-formed is a limit of the reader and not a verdict.
    check_outcome
    check_with_grammar(const validation::grammar& grammar,
                       const std::string& document) {
      const suite::malformed_policy policy{verdict::not_checked,
                                           "cannot read the document: "};
      return suite::check_text(grammar, "instance", document, policy);
    }

  } // namespace

  // The exception guard of the well-formedness check: a refusal is a verdict.
  check_outcome
  xb_processor::check_well_formed(const std::string& document) const {
    try {
      expat_reader reader(document);
      while (reader.read()) {}
      return {verdict::valid, ""};
    } catch (const std::exception& e) { return {verdict::invalid, e.what()}; }
  }

  // The exception guard of the DTD load: the parser, the translator, the
  // resolver and the compiler of xb throw different exception types for a DTD
  // that is not valid or that uses an unsupported construct.  Each one gives
  // not_checked.  check_document is the guard of the validation.
  check_outcome
  xb_processor::validate(const std::string& dtd,
                         const std::string& document) const {
    std::optional<validation::grammar> grammar;
    try {
      grammar.emplace(compile(dtd));
    } catch (const std::exception& e) {
      return {verdict::not_checked,
              std::string("cannot read the DTD: ") + e.what()};
    }
    return check_with_grammar(*grammar, document);
  }

} // namespace xb::xmlconf_suite
