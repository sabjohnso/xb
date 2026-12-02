#pragma once
/// @file
/// The configuration of xb as an XSD processor (selection.hpp).  The run of
/// the validator and the run of the generated code both start from it.

#include "selection.hpp"

namespace xb::xsts {

  /// The configuration of xb: an XSD 1.1 processor.  It has only the
  /// version tokens that the pinned suite uses and that xb supports.
  inline configuration
  xb_configuration() {
    return configuration{{"1.1"}, {"accepted", "stable"}};
  }

} // namespace xb::xsts
