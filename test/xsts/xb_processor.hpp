#pragma once
/// @file
/// The XSTS processor that uses xb: schema_parser, schema_set,
/// validation::grammar and validation::check_document.  It is the only part
/// of the driver that knows the validator of xb (the library xb_xsts_xb).
///
/// load reads each schema document, and each document that an include or an
/// import names with a schemaLocation of a file on disk.  It reads each file
/// one time.  An include or an import whose schemaLocation is not a file
/// (for example a URL) is ignored.  XSD 1.1 Part 1, section 4.2.1: the
/// schemaLocation of an import is a hint; for an include "the attempt must
/// be made but it is not an error for it to fail".  Section 4.2.3, clause 2.4
/// of "Inclusion Constraints and Semantics", permits an included document
/// that does not exist.
///
/// Verdicts (unit/xb_processor_test.cpp checks them):
///   - load: valid when xb parses, resolves and compiles the schema;
///     invalid when one of these steps throws; not_checked when a schema
///     document of the test cannot be read.
///   - check: valid or invalid as check_document gives it.  A document that
///     is not well-formed is invalid.  A file that cannot be read gives
///     not_checked.
///
/// Limit: grammar::compile throws the same exception for a schema that is
/// not valid and for a construct that xb does not support (ISSUES.org,
/// issue 37).  Thus load gives invalid for both.

#include "processor.hpp"
#include "selection.hpp"

namespace xb::xsts {

  /// The configuration of xb: an XSD 1.1 processor.  It has only the
  /// version tokens that the pinned suite uses and that xb supports.
  configuration
  xb_configuration();

  class xb_processor final : public processor {
  public:
    load_outcome
    load(const std::vector<std::filesystem::path>& documents) const override;
  };

} // namespace xb::xsts
