#pragma once
#include <xb/identity_constraint.hpp>
#include <xb/inline_type.hpp>
#include <xb/value_namespaces.hpp>

#include <xb/derivation_controls.hpp>

#include <xb/annotation.hpp>
#include <xb/qname.hpp>
#include <xb/type_alternative.hpp>

#include <optional>
#include <string>
#include <vector>

namespace xb {

  class element_decl {
    friend class component_index;
    qname name_;
    qname type_name_;
    inline_type definition_;
    bool nillable_ = false;
    bool abstract_ = false;
    std::optional<std::string> default_value_;
    std::optional<std::string> fixed_value_;
    std::optional<qname> substitution_group_;
    std::vector<type_alternative> type_alternatives_;
    std::optional<annotation> doc_annotation_;

    derivation_controls block_controls_;
    derivation_controls final_controls_;
    std::vector<qname> additional_heads_;
    bool inherit_type_ = false;

    value_namespaces namespaces_;
    std::vector<identity_constraint> identities_;

  public:
    const auto&
    identities() const {
      return identities_;
    }

    void
    set_identities(std::vector<identity_constraint> ids) {
      identities_ = std::move(ids);
    }

    const value_namespaces&
    namespaces() const {
      return namespaces_;
    }

    void
    set_namespaces(value_namespaces ns) {
      namespaces_ = std::move(ns);
    }

    const derivation_controls&
    block_controls() const {
      return block_controls_;
    }

    void
    set_block_controls(derivation_controls value) {
      block_controls_ = value;
    }

    const derivation_controls&
    final_controls() const {
      return final_controls_;
    }

    void
    set_final_controls(derivation_controls value) {
      final_controls_ = value;
    }

    const std::vector<qname>&
    additional_heads() const {
      return additional_heads_;
    }

    void
    set_additional_heads(std::vector<qname> heads) {
      additional_heads_ = std::move(heads);
    }

    bool
    inherits_head_type() const {
      return inherit_type_;
    }

    void
    inherit_head_type() {
      inherit_type_ = true;
    }

    element_decl() = default;

    element_decl(qname name, qname type_name, bool nillable = false,
                 bool abstract = false,
                 std::optional<std::string> default_value = std::nullopt,
                 std::optional<std::string> fixed_value = std::nullopt,
                 std::optional<qname> substitution_group = std::nullopt,
                 std::vector<type_alternative> type_alternatives = {})
        : name_(std::move(name)), type_name_(std::move(type_name)),
          nillable_(nillable), abstract_(abstract),
          default_value_(std::move(default_value)),
          fixed_value_(std::move(fixed_value)),
          substitution_group_(std::move(substitution_group)),
          type_alternatives_(std::move(type_alternatives)) {}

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

    bool
    nillable() const {
      return nillable_;
    }

    bool
    abstract() const {
      return abstract_;
    }

    const std::optional<std::string>&
    default_value() const {
      return default_value_;
    }

    const std::optional<std::string>&
    fixed_value() const {
      return fixed_value_;
    }

    const std::optional<qname>&
    substitution_group() const {
      return substitution_group_;
    }

    const std::vector<type_alternative>&
    type_alternatives() const {
      return type_alternatives_;
    }

    const std::optional<xb::annotation>&
    doc_annotation() const {
      return doc_annotation_;
    }

    void
    set_type_name(qname type_name) {
      definition_ = {};
      type_name_ = std::move(type_name);
    }

    void
    set_doc_annotation(xb::annotation a) {
      doc_annotation_ = std::move(a);
    }

    bool
    operator==(const element_decl&) const = default;
  };

  struct element_ref {
    qname ref;

    bool
    operator==(const element_ref&) const = default;
  };

} // namespace xb
