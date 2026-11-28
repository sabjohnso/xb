#pragma once

/// @file
/// An xml_reader decorator that gives each event to a document_handler.
///
/// A program that does not use the decorator pays nothing: the readers of
/// xb do not know it.
///
/// Laws (in the xb source tree,
/// test/unit/validation_validating_reader_test.cpp checks them):
///   - Transparency.  For each document, a validating_reader gives the same
///     sequence of (node_type, name, attributes, text, depth, line, column)
///     as the inner reader alone.  Each other member forwards to the inner
///     reader.  So the xml_io helpers (read_text, skip_element) give the
///     same results.
///   - The handler sees exactly that sequence in order, and then exactly
///     one on_end_of_document call.
///   - After the end, read() returns false again and calls no handler
///     function.
///   - An exception from the handler leaves read() unchanged.  An exception
///     from the inner reader leaves read() and the handler gets no end call.
///
/// The decorator keeps references.  The inner reader and the handler must
/// live longer than the decorator.

#include <xb/validation/document_handler.hpp>
#include <xb/xml_reader.hpp>

#include <cstddef>
#include <string_view>

namespace xb::validation {

  class validating_reader final : public xml_reader {
  public:
    validating_reader(xml_reader& inner, document_handler& handler);

    /// Reads the next event from the inner reader.  On true, gives the event
    /// to the handler.  On the first false, tells the handler that the
    /// document ended.
    bool
    read() override;

    xml_node_type
    node_type() const override;

    const qname&
    name() const override;

    std::size_t
    attribute_count() const override;

    const qname&
    attribute_name(std::size_t index) const override;

    std::string_view
    attribute_value(std::size_t index) const override;

    std::string_view
    attribute_value(const qname& name) const override;

    std::string_view
    text() const override;

    std::size_t
    depth() const override;

    std::string_view
    namespace_uri_for_prefix(std::string_view prefix) const override;

    std::size_t
    line() const override;

    std::size_t
    column() const override;

  private:
    xml_reader& inner_;
    document_handler& handler_;
    bool ended_ = false;
  };

} // namespace xb::validation
