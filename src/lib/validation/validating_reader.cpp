#include <xb/validation/validating_reader.hpp>

namespace xb::validation {

  validating_reader::validating_reader(xml_reader& inner,
                                       document_handler& handler)
      : inner_(inner), handler_(handler) {}

  bool
  validating_reader::read() {
    if (ended_) {
      return false;
    } else if (inner_.read()) {
      handler_.on_event(inner_);
      return true;
    } else {
      // Set the flag first: the end call happens one time even when it
      // throws.
      ended_ = true;
      handler_.on_end_of_document();
      return false;
    }
  }

  xml_node_type
  validating_reader::node_type() const {
    return inner_.node_type();
  }

  const qname&
  validating_reader::name() const {
    return inner_.name();
  }

  std::size_t
  validating_reader::attribute_count() const {
    return inner_.attribute_count();
  }

  const qname&
  validating_reader::attribute_name(std::size_t index) const {
    return inner_.attribute_name(index);
  }

  std::string_view
  validating_reader::attribute_value(std::size_t index) const {
    return inner_.attribute_value(index);
  }

  std::string_view
  validating_reader::attribute_value(const qname& name) const {
    return inner_.attribute_value(name);
  }

  std::string_view
  validating_reader::text() const {
    return inner_.text();
  }

  std::size_t
  validating_reader::depth() const {
    return inner_.depth();
  }

  std::string_view
  validating_reader::namespace_uri_for_prefix(std::string_view prefix) const {
    return inner_.namespace_uri_for_prefix(prefix);
  }

  std::size_t
  validating_reader::line() const {
    return inner_.line();
  }

  std::size_t
  validating_reader::column() const {
    return inner_.column();
  }

} // namespace xb::validation
