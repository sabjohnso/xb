#pragma once

/// Loading of XSD schema documents with the documents that they include and
/// import.
///
/// Laws of add_schema_documents:
///   - It reads each root document and each document that an xs:include or
///     an xs:import names with a schemaLocation.
///   - It resolves a schemaLocation against the directory of the document
///     that names it.
///   - It reads each file one time, also when two roots, or a cycle of
///     includes, name the file with different paths.  It identifies a file
///     by its canonical path.
///   - It ignores a schemaLocation that is not a regular file on disk (a
///     URL, a missing file, an empty location).  XSD 1.1 Part 1, 4.2.1:
///     the location of an import is a hint, and for an include it is not
///     an error when the location does not resolve (4.2.3, clause 2.4).
///   - It throws unreadable_schema_file for a root that is not a regular
///     file.  It also throws it for a regular file that it cannot read: a
///     root, or a document that a schemaLocation names.  The exception
///     holds the path of that file.
///   - A document that is not a valid schema document gives the exception
///     of the schema parser.
///   - After an exception, `schemas` can hold some of the documents.

#include <xb/schema_set.hpp>

#include <filesystem>
#include <stdexcept>
#include <vector>

namespace xb {

  /// A schema document that add_schema_documents must read cannot be read.
  /// what() holds the path.
  class unreadable_schema_file : public std::runtime_error {
  public:
    explicit unreadable_schema_file(const std::filesystem::path& path)
        : std::runtime_error("cannot read schema file: " + path.string()),
          path_(path) {}

    const std::filesystem::path&
    path() const noexcept {
      return path_;
    }

  private:
    std::filesystem::path path_;
  };

  /// Adds the root documents and their includes and imports to `schemas`.
  void
  add_schema_documents(const std::vector<std::filesystem::path>& roots,
                       schema_set& schemas);

} // namespace xb
