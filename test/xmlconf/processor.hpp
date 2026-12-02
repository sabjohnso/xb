#pragma once
/// @file
/// The interface between the driver and an XML processor.
///
/// Contract of each implementation:
///   - check_well_formed gives valid for a document that it accepts and
///     invalid, with a message, for a document that it refuses.
///   - validate gets the text of a DTD (the declarations of the internal
///     subset followed by the declarations of the external subset) and the
///     text of a document.  The document holds the same declarations in its
///     internal subset, because xb does not read external entities.
///     validate gives valid or invalid when it could read the DTD, and
///     not_checked, with a message, when it could not read the DTD or does
///     not support a construct of it.

#include "suite/result.hpp"
#include "suite/verdict.hpp"

#include <string>

namespace xb::xmlconf_suite {

  using suite::check_outcome;
  using suite::verdict;

  class processor {
  public:
    virtual ~processor() = default;

    virtual check_outcome
    check_well_formed(const std::string& document) const = 0;

    virtual check_outcome
    validate(const std::string& dtd, const std::string& document) const = 0;
  };

} // namespace xb::xmlconf_suite
