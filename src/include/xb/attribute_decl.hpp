#pragma once
#include <xb/inline_type.hpp>
#include <xb/value_namespaces.hpp>

#include <xb/qname.hpp>

#include <optional>
#include <string>

namespace xb {

  class attribute_decl {
    friend class component_index;
    qname name_;
    qname type_name_;
    inline_type definition_;
    std::optional<std::string> default_value_;
    std::optional<std::string> fixed_value_;

    value_namespaces namespaces_;

  public:
    const value_namespaces&
    namespaces() const {
      return namespaces_;
    }

    void
    set_namespaces(value_namespaces ns) {
      namespaces_ = std::move(ns);
    }

    attribute_decl() = default;

    attribute_decl(qname name, qname type_name,
                   std::optional<std::string> default_value = std::nullopt,
                   std::optional<std::string> fixed_value = std::nullopt)
        : name_(std::move(name)), type_name_(std::move(type_name)),
          default_value_(std::move(default_value)),
          fixed_value_(std::move(fixed_value)) {}

    const qname&
    name() const {
      return name_;
    }

    const inline_type&
    definition() const {
      return definition_;
    }

    void
    set_definition(inline_type definition) {
      type_name_ = {};
      definition_ = std::move(definition);
    }

    const qname&
    type_name() const {
      return type_name_;
    }

    const std::optional<std::string>&
    default_value() const {
      return default_value_;
    }

    const std::optional<std::string>&
    fixed_value() const {
      return fixed_value_;
    }

    bool
    operator==(const attribute_decl&) const = default;
  };

  struct attribute_use {
    qname name;
    qname type_name;
    bool required = false;
    std::optional<std::string> default_value;
    std::optional<std::string> fixed_value;

    /// True when the schema has use="prohibited" for the attribute.  The
    /// schema parser sets this field.
    bool prohibited = false;
    /// True when the use is a reference (ref="...") to a global attribute.
    /// Then `name` is the name of the global attribute, and `type_name` is
    /// empty: the type is in the global declaration.
    bool is_reference = false;
    value_namespaces namespaces = {};
    inline_type definition = {};

    /// True when the use has no type name and is not required.  The code
    /// generator skips such a use.  The use can be a prohibited attribute,
    /// a reference to a global attribute, or an attribute with the type
    /// xs:anySimpleType.
    bool
    is_untyped_and_optional() const {
      return type_name.local_name().empty() &&
             type_name.namespace_uri().empty() && !required;
    }

    bool
    operator==(const attribute_use&) const = default;
  };

  struct attribute_group_ref {
    qname ref;

    bool
    operator==(const attribute_group_ref&) const = default;
  };

} // namespace xb
