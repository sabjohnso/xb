#pragma once
/// @file
/// The processor that uses xb: expat_reader for the well-formedness check;
/// dtd_parser, dtd_translate, schema_set::resolve,
/// validation::grammar::compile and validation::check_document for the
/// validity check.  It is the only part of the driver that knows the xb
/// library.
///
/// Verdicts (unit/xb_processor_test.cpp checks them):
///   - check_well_formed: valid when expat_reader reads the whole document;
///     invalid, with the message of the reader, when it throws.
///   - validate: not_checked, with a detail that starts with "cannot read the
///     DTD", when the parser, the translator, the resolver or the compiler
///     throws.  Otherwise valid or invalid as check_document gives it, with
///     the first error as the detail.  A document that xb refuses as not
///     well-formed is not_checked, with a detail that starts with "cannot
///     read the document": the documents of the validity tests are
///     well-formed, so the refusal is a limit of the reader, and it must
///     not count as the verdict invalid.

#include "processor.hpp"

namespace xb::xmlconf_suite {

  class xb_processor final : public processor {
  public:
    check_outcome
    check_well_formed(const std::string& document) const override;

    check_outcome
    validate(const std::string& dtd,
             const std::string& document) const override;
  };

} // namespace xb::xmlconf_suite
