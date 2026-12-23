#pragma once

#include <xb/derivation_controls.hpp>

#include <xb/annotation.hpp>
#include <xb/assertion.hpp>
#include <xb/facet_set.hpp>
#include <xb/qname.hpp>
#include <xb/schema_fwd.hpp>

#include <optional>
#include <vector>

namespace xb {

  class simple_type {
    friend class component_index;
    qname name_;
    bool anonymous_ = false;
    std::string declaration_hint_;
    simple_type_variety variety_ = simple_type_variety::atomic;
    qname base_type_name_;
    facet_set facets_;
    std::vector<simple_type> inline_types_;
    std::optional<qname> item_type_name_;
    std::vector<qname> member_type_names_;
    std::vector<assertion> assertions_;
    std::optional<annotation> doc_annotation_;

    derivation_controls final_controls_;

  public:
    const derivation_controls&
    final_controls() const {
      return final_controls_;
    }

    void
    set_final_controls(derivation_controls value) {
      final_controls_ = value;
    }

    // An inline restriction base or list item is the sole child.
    // Union children follow the named members in document order.
    const std::vector<simple_type>&
    inline_types() const {
      return inline_types_;
    }

    void
    set_inline_types(std::vector<simple_type> types) {
      inline_types_ = std::move(types);
    }

    simple_type() = default;

    simple_type(qname name, simple_type_variety variety, qname base_type_name,
                facet_set facets = {},
                std::optional<qname> item_type_name = std::nullopt,
                std::vector<qname> member_type_names = {},
                std::vector<assertion> assertions = {})
        : name_(std::move(name)), variety_(variety),
          base_type_name_(std::move(base_type_name)),
          facets_(std::move(facets)),
          item_type_name_(std::move(item_type_name)),
          member_type_names_(std::move(member_type_names)),
          assertions_(std::move(assertions)) {}

    const std::string&
    declaration_hint() const {
      return declaration_hint_;
    }

    bool
    anonymous() const {
      return anonymous_;
    }

    void
    mark_anonymous() {
      anonymous_ = true;
    }

    const qname&
    name() const {
      return name_;
    }

    simple_type_variety
    variety() const {
      return variety_;
    }

    const qname&
    base_type_name() const {
      return base_type_name_;
    }

    const facet_set&
    facets() const {
      return facets_;
    }

    const std::optional<qname>&
    item_type_name() const {
      return item_type_name_;
    }

    const std::vector<qname>&
    member_type_names() const {
      return member_type_names_;
    }

    const std::vector<assertion>&
    assertions() const {
      return assertions_;
    }

    const std::optional<xb::annotation>&
    doc_annotation() const {
      return doc_annotation_;
    }

    void
    set_doc_annotation(xb::annotation a) {
      doc_annotation_ = std::move(a);
    }

    void
    set_name(qname name) {
      name_ = std::move(name);
    }

    /// True when `other` has the same definition and the name (and the
    /// documentation) is the only possible difference.
    bool
    same_definition(const simple_type& other) const {
      return final_controls_ == other.final_controls_ &&
             variety_ == other.variety_ &&
             base_type_name_ == other.base_type_name_ &&
             inline_types_ == other.inline_types_ && facets_ == other.facets_ &&
             item_type_name_ == other.item_type_name_ &&
             member_type_names_ == other.member_type_names_ &&
             assertions_ == other.assertions_;
    }

    bool
    operator==(const simple_type&) const = default;
  };

} // namespace xb
