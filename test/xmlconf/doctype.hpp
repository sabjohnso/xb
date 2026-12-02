#pragma once
/// @file
/// The DOCTYPE of an XML document, read from its text.  xb has no function
/// that gives the internal subset of a document, and its XML reader does not
/// read external entities.  Thus the driver reads the DOCTYPE itself, and
/// puts the external subset into the internal subset.
///
/// Laws (unit/doctype_test.cpp checks them):
///   - find_doctype gives std::nullopt for a document without DOCTYPE before
///     the root element, for a document that ends inside the DOCTYPE, and
///     for a document in a UTF-16 encoding (a byte order mark of UTF-16).
///   - A comment or a processing instruction before the DOCTYPE can contain
///     the text "<!DOCTYPE"; it is not the DOCTYPE.
///   - A quoted string, a comment and a processing instruction in the
///     internal subset can contain "]" and ">"; they do not end the subset.
///   - The text document.substr(begin, end - begin) is the DOCTYPE, from
///     "<!DOCTYPE" to the closing ">".
///   - merge_external_subset gives the document with a DOCTYPE that has the
///     name of the root, no external identifier, and the internal subset
///     followed by a line feed and the external subset.  It removes the byte
///     order mark and the text declaration at the start of the external
///     subset.  It does not change the text outside the DOCTYPE.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace xb::xmlconf_suite {

  struct doctype {
    std::string root;
    std::optional<std::string> public_id;
    std::optional<std::string> system_id;
    std::string internal_subset; ///< Empty when there is none.
    std::size_t begin = 0;       ///< Offset of "<!DOCTYPE".
    std::size_t end = 0;         ///< Offset after the closing ">".
  };

  std::optional<doctype>
  find_doctype(std::string_view document);

  /// The declarations of the merged DOCTYPE: the internal subset, a line
  /// feed, and the external subset without its byte order mark and its text
  /// declaration.
  std::string
  merged_subset(const doctype& found, std::string_view external_subset);

  std::string
  merge_external_subset(std::string_view document, const doctype& found,
                        std::string_view external_subset);

} // namespace xb::xmlconf_suite
