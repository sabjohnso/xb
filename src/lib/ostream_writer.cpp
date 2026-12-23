#include <xb/namespace_uri.hpp>
#include <xb/ostream_writer.hpp>
#include <xb/xml_escape.hpp>

#include "undoable_map.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xb {

  namespace {

    // The prefix that is bound to a URI.  The serial number orders the
    // declarations in time: a higher number is a newer declaration.
    struct prefix_binding {
      std::string prefix;
      std::size_t serial;
    };

    // The default namespace in scope ("" when there is none) and the serial
    // number of its declaration.
    struct default_namespace {
      std::string uri;
      std::size_t serial = 0;
    };

  } // namespace

  struct ostream_writer::impl {
    std::ostream& os;

    // The prefixes in scope.  Invariant: uri_of_prefix maps each prefix to
    // its URI, and prefix_of_uri maps a URI to the newest prefix that is
    // bound to it and not hidden.  Neither map holds the empty prefix.
    undoable_map<std::string> uri_of_prefix;
    undoable_map<prefix_binding> prefix_of_uri;
    std::size_t next_serial = 0;

    // Invariant: an element name written without a prefix is in this
    // namespace.
    default_namespace default_ns;

    // The number n of the newest generated prefix "ns<n>" in scope, or 0.
    // The search for a new generated prefix starts after it.  An element
    // restores the number at its end, so a sibling can use the prefix again.
    unsigned generated_prefix_number = 0;

    // Pending tag state: start_element() buffers its name;
    // namespace_declaration() and attribute() accumulate onto this buffer; the
    // tag is flushed (written) when child content arrives or end_element() is
    // called.
    bool tag_pending = false;
    qname pending_name;

    struct pending_attr {
      qname name;
      std::string value;
    };

    std::vector<pending_attr> pending_attrs;

    struct pending_ns {
      std::string prefix;
      std::string uri;
    };

    std::vector<pending_ns> pending_ns_decls;

    struct element_frame {
      qname name;
      bool has_content;
      bool has_child_elements;
      // The state of the prefix maps at the start of the element.
      std::size_t prefix_mark;
      std::size_t uri_mark;
      // The value of generated_prefix_number at the start of the element.
      unsigned generated_prefix_mark;
      // The default namespace before this element changed it, or nullopt
      // if this element did not change it.
      std::optional<default_namespace> previous_default_ns;
    };

    std::vector<element_frame> stack;
    int indent_size = 0;

    explicit impl(std::ostream& os, int indent) : os(os), indent_size(indent) {}

    void
    write_indent(int depth) {
      for (int i = 0; i < depth * indent_size; ++i) {
        os << ' ';
      }
    }

    // The prefix of an element name in uri: "" for none, nullopt when the
    // name has no way to resolve in the scope.  A default declaration and a
    // prefix declaration can both name uri; the newer one wins.
    std::optional<std::string_view>
    element_prefix(const std::string& uri) const {
      const prefix_binding* binding = prefix_of_uri.find(uri);
      if (uri == default_ns.uri &&
          (binding == nullptr || default_ns.serial > binding->serial)) {
        return std::string_view();
      } else if (binding != nullptr) {
        return std::string_view(binding->prefix);
      } else {
        return std::nullopt;
      }
    }

    // The prefix that is bound to uri in the scope, or nullopt.
    std::optional<std::string_view>
    bound_prefix(const std::string& uri) const {
      const prefix_binding* binding = prefix_of_uri.find(uri);
      if (binding != nullptr) {
        return std::string_view(binding->prefix);
      } else {
        return std::nullopt;
      }
    }

    // The prefix of an attribute name in uri: "" for none, nullopt when the
    // name has no way to resolve in the scope.  The default namespace does
    // not apply to an attribute.  The cheap tests come before the lookup.
    std::optional<std::string_view>
    attribute_prefix(const std::string& uri) const {
      if (uri.empty()) {
        return std::string_view();
      } else if (uri == namespace_uri::xml) {
        return std::string_view("xml");
      } else {
        return bound_prefix(uri);
      }
    }

    void
    write_qualified(std::optional<std::string_view> prefix, const qname& name) {
      if (prefix && !prefix->empty()) os << *prefix << ':';
      os << name.local_name();
    }

    void
    write_element_name(const qname& name) {
      write_qualified(element_prefix(name.namespace_uri()), name);
    }

    void
    write_attribute_name(const qname& name) {
      write_qualified(attribute_prefix(name.namespace_uri()), name);
    }

    // Makes uri the default namespace for the open element and the elements
    // in it.  end_element() restores the previous default.
    void
    set_default_namespace(const std::string& uri, std::size_t serial) {
      auto& frame = stack.back();
      if (!frame.previous_default_ns) frame.previous_default_ns = default_ns;
      default_ns = {uri, serial};
    }

    // Binds prefix to uri.  An older binding of the same prefix ends: the
    // URI of that binding loses the prefix, so that no name resolves to the
    // wrong namespace.  end_element() undoes the change.
    void
    bind_prefix(const std::string& prefix, const std::string& uri,
                std::size_t serial) {
      const std::string* old_uri = uri_of_prefix.find(prefix);
      if (old_uri != nullptr) {
        const prefix_binding* old = prefix_of_uri.find(*old_uri);
        if (old != nullptr && old->prefix == prefix)
          prefix_of_uri.erase(*old_uri);
      }
      uri_of_prefix.set(prefix, uri);
      prefix_of_uri.set(uri, {prefix, serial});
    }

    // Declares prefix (empty for the default namespace) on the open element
    // and buffers the xmlns declaration.  The serial number tells element
    // names which declaration of the same URI to use (see element_prefix).
    void
    declare_namespace(const std::string& prefix, const std::string& uri,
                      std::size_t serial) {
      if (prefix.empty()) {
        set_default_namespace(uri, serial);
      } else {
        bind_prefix(prefix, uri, serial);
      }
      pending_ns_decls.push_back({prefix, uri});
    }

    // A declaration of the caller, or one that the writer needs for an
    // element name.  It is newer than each earlier declaration.
    void
    declare_namespace(const std::string& prefix, const std::string& uri) {
      declare_namespace(prefix, uri, ++next_serial);
    }

    // A declaration that only an attribute name needs.  It is older than
    // each other declaration, so that it never changes how an element name
    // is written.
    void
    declare_attribute_namespace(const std::string& uri) {
      declare_namespace(unused_prefix(), uri, 0);
    }

    bool
    declares_default_here() const {
      return std::any_of(pending_ns_decls.begin(), pending_ns_decls.end(),
                         [](const auto& d) { return d.prefix.empty(); });
    }

    // A prefix of the form "ns<n>" that is not bound in the scope of the
    // open element.  A prefix of the caller in scope is bound, so the new
    // prefix never hides it.
    std::string
    unused_prefix() {
      std::string candidate;
      do {
        candidate = "ns" + std::to_string(++generated_prefix_number);
      } while (uri_of_prefix.find(candidate) != nullptr);
      return candidate;
    }

    // Keeps the invariant of default_ns for the pending element name.  When
    // the name has no prefix and is not in the default namespace, declare
    // its namespace as the default (xmlns="" for no namespace).  When the
    // element already declares another default, give the name a new prefix.
    // The function changes no state when it throws.
    void
    declare_default_namespace_if_needed() {
      const auto& uri = pending_name.namespace_uri();
      if (uri == default_ns.uri || prefix_of_uri.find(uri) != nullptr) {
        // The name resolves as written.
      } else if (!declares_default_here()) {
        declare_namespace("", uri);
      } else if (!uri.empty()) {
        declare_namespace(unused_prefix(), uri);
      } else {
        throw std::invalid_argument(
            "ostream_writer: an element in no namespace can not declare a "
            "default namespace");
      }
    }

    // Gives a prefix to each namespace of an attribute that has no prefix in
    // scope.
    void
    declare_attribute_prefixes() {
      for (const auto& attr : pending_attrs) {
        const auto& uri = attr.name.namespace_uri();
        if (!attribute_prefix(uri)) declare_attribute_namespace(uri);
      }
    }

    void
    write_namespace_declarations() {
      for (const auto& ns : pending_ns_decls) {
        if (ns.prefix.empty()) {
          os << " xmlns=\"";
        } else {
          os << " xmlns:" << ns.prefix << "=\"";
        }
        escape_attribute(os, ns.uri);
        os << '"';
      }
    }

    void
    write_attributes() {
      for (const auto& attr : pending_attrs) {
        os << ' ';
        write_attribute_name(attr.name);
        os << "=\"";
        escape_attribute(os, attr.value);
        os << '"';
      }
    }

    // Write the buffered opening tag to the stream.  The tag stays pending
    // when a declaration step throws.
    void
    flush_pending_tag() {
      if (tag_pending) {
        declare_default_namespace_if_needed();
        declare_attribute_prefixes();
        tag_pending = false;

        os << '<';
        write_element_name(pending_name);
        write_namespace_declarations();
        write_attributes();

        pending_ns_decls.clear();
        pending_attrs.clear();
      }
    }

    // Ensure the most recent open tag is flushed and closed with '>'.
    // Called before writing child content (text, child elements).
    // When indent > 0 and child elements follow, the newline is emitted
    // by start_element before writing the child's indent.
    void
    flush_and_close_tag() {
      if (tag_pending) {
        flush_pending_tag();
        os << '>';
        if (!stack.empty()) { stack.back().has_content = true; }
      }
    }

    // Ends the scope of the namespace bindings of the element of frame.
    void
    restore_scope(element_frame& frame) {
      if (frame.previous_default_ns)
        default_ns = std::move(*frame.previous_default_ns);
      uri_of_prefix.rollback(frame.prefix_mark);
      prefix_of_uri.rollback(frame.uri_mark);
      generated_prefix_number = frame.generated_prefix_mark;
    }
  };

  ostream_writer::ostream_writer(std::ostream& os, int indent)
      : impl_(std::make_unique<impl>(os, indent)) {}

  ostream_writer::~ostream_writer() = default;
  ostream_writer::ostream_writer(ostream_writer&&) noexcept = default;
  ostream_writer&
  ostream_writer::operator=(ostream_writer&&) noexcept = default;

  void
  ostream_writer::start_element(const qname& name) {
    // Flush any previously open tag (it now has child content)
    impl_->flush_and_close_tag();

    // Mark parent as having content and child elements
    if (!impl_->stack.empty()) {
      impl_->stack.back().has_content = true;
      impl_->stack.back().has_child_elements = true;
    }

    // Write newline + indent before opening tag (not for root element)
    if (impl_->indent_size > 0 && !impl_->stack.empty()) {
      impl_->os << '\n';
      impl_->write_indent(static_cast<int>(impl_->stack.size()));
    }

    impl_->stack.push_back({name, false, false, impl_->uri_of_prefix.mark(),
                            impl_->prefix_of_uri.mark(),
                            impl_->generated_prefix_number, std::nullopt});
    impl_->tag_pending = true;
    impl_->pending_name = name;
  }

  void
  ostream_writer::end_element() {
    // A pending tag is written while the frame of its element is still on
    // the stack, so that a namespace declaration on it belongs to it.
    const bool self_closing = impl_->tag_pending;
    if (self_closing) impl_->flush_pending_tag();

    auto frame = std::move(impl_->stack.back());
    impl_->stack.pop_back();

    if (self_closing) {
      // No child content was written.
      impl_->os << "/>";
    } else {
      // Indent closing tag if this element had child elements
      if (impl_->indent_size > 0 && frame.has_child_elements) {
        impl_->os << '\n';
        impl_->write_indent(static_cast<int>(impl_->stack.size()));
      }
      impl_->os << "</";
      impl_->write_element_name(frame.name);
      impl_->os << '>';
    }

    // Trailing newline after root element
    if (impl_->indent_size > 0 && impl_->stack.empty()) { impl_->os << '\n'; }

    impl_->restore_scope(frame);
  }

  void
  ostream_writer::attribute(const qname& name, std::string_view value) {
    impl_->pending_attrs.push_back({name, std::string(value)});
  }

  void
  ostream_writer::characters(std::string_view text) {
    impl_->flush_and_close_tag();
    if (!impl_->stack.empty()) { impl_->stack.back().has_content = true; }
    escape_text(impl_->os, text);
  }

  void
  ostream_writer::namespace_declaration(std::string_view prefix,
                                        std::string_view uri) {
    impl_->declare_namespace(std::string(prefix), std::string(uri));
  }

  std::string
  ostream_writer::qname_value(const qname& name) {
    if (impl_->tag_pending) {
      const auto& uri = name.namespace_uri();
      if (uri.empty()) {
        // An unprefixed value must stay in no namespace. Reserve the empty
        // default and let the pending element acquire a prefix if needed.
        if (impl_->declares_default_here()) {
          for (auto& declaration : impl_->pending_ns_decls)
            if (declaration.prefix.empty()) declaration.uri.clear();
          impl_->set_default_namespace("", ++impl_->next_serial);
        } else if (!impl_->default_ns.uri.empty() ||
                   !impl_->pending_name.namespace_uri().empty()) {
          impl_->declare_namespace("", "");
        }
        return name.local_name();
      }
      if (uri == namespace_uri::xml) return "xml:" + name.local_name();
      if (!impl_->bound_prefix(uri)) impl_->declare_attribute_namespace(uri);
      return std::string(*impl_->bound_prefix(uri)) + ":" + name.local_name();
    } else
      throw std::logic_error("QName value needs an open start tag");
  }

  void
  ostream_writer::xml_declaration() {
    impl_->os << R"(<?xml version="1.0" encoding="UTF-8"?>)" << '\n';
  }

} // namespace xb
