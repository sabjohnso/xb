#pragma once
/// @file
/// The interface between the driver and a RELAX NG processor.
///
/// Contract of each implementation:
///   - load gives a verdict for a file that cannot be read, for a schema
///     that is not valid and for a construct that it does not support.
///   - load gives a schema exactly when its verdict is valid.
///   - check gives valid or invalid when it could read the document.

#include "suite/result.hpp"
#include "suite/verdict.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace xb::relaxng_suite {

  using suite::check_outcome;
  using suite::verdict;

  /// A schema that loaded, ready to check instance documents.
  class loaded_schema {
  public:
    virtual ~loaded_schema() = default;

    /// Checks the text of one instance document.
    virtual check_outcome
    check(const std::string& document) const = 0;
  };

  struct load_outcome {
    check_outcome outcome;
    std::unique_ptr<const loaded_schema> schema; ///< Null unless valid.
  };

  class processor {
  public:
    virtual ~processor() = default;

    /// Loads the schema in `schema_file`.  The files that it names with
    /// externalRef and include are relative to its directory.
    virtual load_outcome
    load(const std::filesystem::path& schema_file) const = 0;
  };

} // namespace xb::relaxng_suite
