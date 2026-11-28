#pragma once

/// @file
/// The interface between the validating_reader and a validator.

#include <xb/xml_reader.hpp>

namespace xb::validation {

  /// Receives each event of a document.  The validator implements it.
  class document_handler {
  public:
    virtual ~document_handler() = default;

    /// Called after each successful read().  `event` is positioned at that
    /// event.  It is valid only during the call.
    virtual void
    on_event(const xml_reader& event) = 0;

    /// Called one time, when read() first returns false.
    virtual void
    on_end_of_document() = 0;
  };

} // namespace xb::validation
