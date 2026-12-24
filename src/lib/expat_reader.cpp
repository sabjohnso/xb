#include "dtd_rules.hpp"
#include "expat_parser.hpp"
#include <xb/expat_reader.hpp>

#include <xb/namespace_uri.hpp>

namespace xb::detail::expat {
  void
  event_reader::qualify_xml_names() {
    auto qualify = [](qname& name) {
      if (name.local_name().starts_with("xml:"))
        name = dtd::xml_name(name.local_name());
    };
    for (auto& event : events_) {
      qualify(event.name);
      for (auto& attr : event.attributes)
        qualify(attr.name);
    }
  }

  // The prefix scope holds the declarations of an element from its start
  // event up to and including its end event.
  void
  event_reader::enter_event(std::size_t index) {
    const auto& ev = events_[index];
    if (ev.type == xml_node_type::start_element && !ev.ns_decls.empty()) {
      scope_.enter(ev.ns_decls);
      declaring_open_.push_back(index);
    }
  }

  void
  event_reader::leave_event(std::size_t index) {
    const auto& ev = events_[index];
    if (ev.type == xml_node_type::end_element && ev.element_declares) {
      scope_.leave(events_[declaring_open_.back()].ns_decls);
      declaring_open_.pop_back();
    }
  }

  bool
  event_reader::read() {
    if (cursor_ < events_.size()) {
      if (cursor_ > 0) leave_event(cursor_ - 1);
      enter_event(cursor_);
      cursor_++;
      return true;
    } else {
      return false;
    }
  }

  xml_node_type
  event_reader::node_type() const {
    return events_[cursor_ - 1].type;
  }

  const qname&
  event_reader::name() const {
    return events_[cursor_ - 1].name;
  }

  std::size_t
  event_reader::attribute_count() const {
    return events_[cursor_ - 1].attributes.size();
  }

  const qname&
  event_reader::attribute_name(std::size_t index) const {
    return events_[cursor_ - 1].attributes[index].name;
  }

  std::string_view
  event_reader::attribute_value(std::size_t index) const {
    return events_[cursor_ - 1].attributes[index].value;
  }

  std::string_view
  event_reader::attribute_value(const qname& attr_name) const {
    const auto& attrs = events_[cursor_ - 1].attributes;
    for (const auto& attr : attrs) {
      if (attr.name == attr_name) { return attr.value; }
    }
    return {};
  }

  std::string_view
  event_reader::text() const {
    return events_[cursor_ - 1].text;
  }

  std::size_t
  event_reader::depth() const {
    return events_[cursor_ - 1].depth;
  }

  std::string_view
  event_reader::namespace_uri_for_prefix(std::string_view prefix) const {
    // Namespaces in XML §3 binds xml even without a declaration.
    if (prefix == "xml") return namespace_uri::xml;
    // One hash lookup: read() keeps the declarations in scope up to date.
    return scope_.find(prefix);
  }

  std::size_t
  event_reader::line() const {
    return events_[cursor_ - 1].line;
  }

  std::size_t
  event_reader::column() const {
    return events_[cursor_ - 1].column;
  }

} // namespace xb::detail::expat

namespace xb {
  struct expat_reader::impl {
    detail::expat::event_reader events;
  };

  expat_reader::expat_reader(std::string_view xml)
      : expat_reader(xml, expat_reader_options{}) {}

  expat_reader::expat_reader(std::string_view xml,
                             const expat_reader_options& options)
      : impl_(
            std::make_unique<impl>(detail::expat::parser(options).parse(xml))) {
  }

  expat_reader::~expat_reader() = default;
  expat_reader::expat_reader(expat_reader&&) noexcept = default;
  expat_reader&
  expat_reader::operator=(expat_reader&&) noexcept = default;

  bool
  expat_reader::read() {
    return impl_->events.read();
  }

  xml_node_type
  expat_reader::node_type() const {
    return impl_->events.node_type();
  }

  const qname&
  expat_reader::name() const {
    return impl_->events.name();
  }

  std::size_t
  expat_reader::attribute_count() const {
    return impl_->events.attribute_count();
  }

  const qname&
  expat_reader::attribute_name(std::size_t index) const {
    return impl_->events.attribute_name(index);
  }

  std::string_view
  expat_reader::attribute_value(std::size_t index) const {
    return impl_->events.attribute_value(index);
  }

  std::string_view
  expat_reader::attribute_value(const qname& name) const {
    return impl_->events.attribute_value(name);
  }

  std::string_view
  expat_reader::text() const {
    return impl_->events.text();
  }

  std::size_t
  expat_reader::depth() const {
    return impl_->events.depth();
  }

  std::string_view
  expat_reader::namespace_uri_for_prefix(std::string_view prefix) const {
    return impl_->events.namespace_uri_for_prefix(prefix);
  }

  std::size_t
  expat_reader::line() const {
    return impl_->events.line();
  }

  std::size_t
  expat_reader::column() const {
    return impl_->events.column();
  }

} // namespace xb
