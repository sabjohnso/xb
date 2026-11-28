#pragma once
/// @file
/// The interface between the XSTS driver and a schema processor.
///
/// The driver knows only this interface.  xb_processor.hpp gives the
/// implementation that uses xb.  A test gives a fake implementation.
///
/// Contract of each implementation:
///   - load and check give a verdict for a file that cannot be read, for a
///     schema that is not valid and for a document that is not valid.
///   - load gives a schema exactly when its verdict is valid.
///   - check gives valid or invalid when it could read the document, and
///     not_checked when it could not.

#include "verdict.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace xb::xsts {

  struct check_outcome {
    verdict result = verdict::not_checked;
    std::string detail; ///< Why the result is not valid, or empty.
  };

  /// A schema that loaded, ready to check instance documents.
  class loaded_schema {
  public:
    virtual ~loaded_schema() = default;

    virtual check_outcome
    check(const std::filesystem::path& instance) const = 0;
  };

  struct load_outcome {
    check_outcome outcome;
    std::unique_ptr<const loaded_schema> schema; ///< Null unless valid.
  };

  class processor {
  public:
    virtual ~processor() = default;

    /// Loads the schema documents of one schema test as one schema.
    virtual load_outcome
    load(const std::vector<std::filesystem::path>& documents) const = 0;
  };

} // namespace xb::xsts
