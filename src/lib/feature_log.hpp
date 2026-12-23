#pragma once

#include <xb/qname.hpp>

#include <string_view>

namespace xb::feature_log {

  /// The feature log: a measurement aid for the feature coverage gate
  /// (scripts/feature_coverage.py). It is not a function of xb.
  ///
  /// Laws:
  ///  - When the environment variable XB_FEATURE_LOG names a directory,
  ///    each schema document that xb reads is written into that directory.
  ///    One file holds one distinct text. The name of the file is the hash
  ///    of the text, and its extension is the extension of the language of
  ///    the text: .xsd, .rng, .sch, .dtd or .rnc.
  ///  - The log writes the text only one time. A text that xb reads many
  ///    times gives one file.
  ///  - An XML document is a schema document when the namespace of its
  ///    root element is the XSD namespace (.xsd), RELAX NG (.rng) or
  ///    Schematron (.sch). The log ignores any other XML document.
  ///  - When XB_FEATURE_LOG is not set, the log does nothing. It reads the
  ///    variable one time.
  ///  - A failure to write is ignored. The log never throws.
  ///  - A reader never sees a half-written file. The log writes a text to a
  ///    temporary name in the same directory and then links it to its final
  ///    name (an atomic step that never replaces a file). Parallel
  ///    processes can share one directory.
  ///  - Two different texts never share one file. If the file of a name
  ///    holds another text (a hash collision), the log tries the name with
  ///    a suffix "-1", "-2" and so on.
  ///
  /// Design decision: the log is process-wide state that the parsers call
  /// directly. The alternative is a sink that each parser interface takes
  /// as an argument. That adds public interface to xb for a measurement
  /// aid. The state is private to the library and the log is off unless
  /// the environment variable is set.

  /// Records the XML document `text` that has the root element `root`.
  void
  record_xml(std::string_view text, const qname& root) noexcept;

  /// Records the text of a DTD.
  void
  record_dtd(std::string_view text) noexcept;

  /// Records the text of a RELAX NG compact schema.
  void
  record_compact(std::string_view text) noexcept;

} // namespace xb::feature_log
