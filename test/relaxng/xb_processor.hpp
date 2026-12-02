#pragma once
/// @file
/// The processor that uses xb: rng_xml_parser, rng_simplify, rng_translate,
/// schema_set::resolve, validation::grammar::compile and
/// validation::check_document.  It is the only part of the driver that knows
/// the xb library.
///
/// Verdicts (unit/xb_processor_test.cpp checks them):
///   - load: valid when xb parses, simplifies, translates, resolves and
///     compiles the schema.
///   - load: invalid when a step throws an error of the schema (see
///     is_schema_error): the text is not well-formed XML, it is not RELAX NG
///     syntax, or a reference has no definition.
///   - load: not_checked, with the detail "xb cannot load the schema: ...",
///     when a step throws another error: an unsupported construct or an
///     error of xb itself is not a correct refusal of an incorrect schema.
///   - load: not_checked, for a schema with an externalRef or an include
///     element of RELAX NG (ISSUES.org, issue 57: rng_simplify has no
///     resolver).  RELAX NG section 8 permits that a validator that cannot
///     retrieve a resource does not give a result.
///   - load: not_checked when the file cannot be read.
///   - check: valid or invalid as check_document gives it.  A document that
///     is not well-formed is invalid.

#include "processor.hpp"

#include <exception>
#include <functional>
#include <string>

namespace xb::relaxng_suite {

  /// The rule that tells an error in the schema from a failure of xb.  The
  /// parser, the translator, the resolver and the compiler of xb throw the
  /// same exception types for both, so the rule reads the beginning of the
  /// message of a std::runtime_error: "XML parse error" (the schema is not
  /// well-formed XML), "rng_parser: " (it is not RELAX NG syntax) and
  /// "schema_set: unresolved" (a reference has no definition).  Any other
  /// message, and any other exception type, is not an error of the schema.
  bool
  is_schema_error(const std::exception& error);

  /// The outcome of a load that threw `error`: invalid for an error of the
  /// schema, and else not_checked.
  load_outcome
  load_failure(const std::exception& error);

  class xb_processor final : public processor {
  public:
    load_outcome
    load(const std::filesystem::path& schema_file) const override;
  };

  /// The text of a schema in the RELAX NG compact syntax, written by xb from
  /// the schema in the XML syntax that `schema_xml` holds (the steps of
  /// "xb convert").  Throws as the XML parser and the writer do.
  std::string
  compact_syntax_of(const std::string& schema_xml);

  /// The outcome of a load whose round trip through the compact syntax threw
  /// `error`: the schema is correct, so xb fails.  invalid, with the detail
  /// "compact syntax round trip: <message>".
  load_outcome
  compact_round_trip_failure(const std::exception& error);

  /// The processor of the compact syntax run: the same as xb_processor, but
  /// the schema goes through the compact syntax first.  load writes the
  /// schema with rng_compact_write, reads the text again with
  /// rng_compact_parser, and then simplifies, translates, resolves and
  /// compiles the pattern that it read.  The documents are checked as
  /// xb_processor checks them.  The verdicts for a schema that is not
  /// correct, for externalRef and include, and for a file that cannot be
  /// read are the verdicts of xb_processor.  A failure of the write or of
  /// the second read is invalid (see compact_round_trip_failure).
  ///
  /// The seam of the round trip: the compact_text_filter gets the text that
  /// the writer wrote, and gives the text that the reader reads.  The default
  /// filter gives the same text.  A unit test uses a filter that breaks the
  /// text, or that throws, to reach the failure of the round trip; the
  /// writer and the reader of xb give no such failure for a schema of the
  /// suite.
  using compact_text_filter = std::function<std::string(std::string)>;

  class xb_compact_processor final : public processor {
  public:
    xb_compact_processor();
    explicit xb_compact_processor(compact_text_filter between);

    load_outcome
    load(const std::filesystem::path& schema_file) const override;

  private:
    compact_text_filter between_;
  };

} // namespace xb::relaxng_suite
