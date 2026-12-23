#pragma once

#include <xb/derivation_controls.hpp>

#include <xb/annotation.hpp>
#include <xb/assertion.hpp>
#include <xb/attribute_decl.hpp>
#include <xb/content_type.hpp>
#include <xb/open_content.hpp>
#include <xb/qname.hpp>
#include <xb/wildcard.hpp>

#include <optional>
#include <vector>

namespace xb {

  class complex_type {
    friend class component_index;
    qname name_;
    bool anonymous_ = false;
    std::string declaration_hint_;
    bool abstract_ = false;
    bool mixed_ = false;
    content_type content_;
    std::vector<attribute_use> attributes_;
    std::vector<attribute_group_ref> attribute_group_refs_;
    std::optional<wildcard> attribute_wildcard_;
    std::optional<open_content> open_content_;
    std::vector<assertion> assertions_;
    std::optional<annotation> doc_annotation_;

    derivation_controls block_controls_;
    derivation_controls final_controls_;

  public:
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

    complex_type() = default;

    complex_type(qname name, bool abstract, bool mixed, content_type content,
                 std::vector<attribute_use> attributes = {},
                 std::vector<attribute_group_ref> attribute_group_refs = {},
                 std::optional<wildcard> attribute_wildcard = std::nullopt,
                 std::optional<open_content> oc = std::nullopt,
                 std::vector<assertion> assertions = {})
        : name_(std::move(name)), abstract_(abstract), mixed_(mixed),
          content_(std::move(content)), attributes_(std::move(attributes)),
          attribute_group_refs_(std::move(attribute_group_refs)),
          attribute_wildcard_(std::move(attribute_wildcard)),
          open_content_(std::move(oc)), assertions_(std::move(assertions)) {}

    complex_type(const complex_type&) = delete;
    complex_type&
    operator=(const complex_type&) = delete;

    complex_type(complex_type&&) = default;
    complex_type&
    operator=(complex_type&&) = default;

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

    bool
    abstract() const {
      return abstract_;
    }

    bool
    mixed() const {
      return mixed_;
    }

    const content_type&
    content() const {
      return content_;
    }

    const std::vector<attribute_use>&
    attributes() const {
      return attributes_;
    }

    const std::vector<attribute_group_ref>&
    attribute_group_refs() const {
      return attribute_group_refs_;
    }

    const std::optional<wildcard>&
    attribute_wildcard() const {
      return attribute_wildcard_;
    }

    const std::optional<open_content>&
    open_content_value() const {
      return open_content_;
    }

    const std::vector<assertion>&
    assertions() const {
      return assertions_;
    }

    void
    add_assertion(assertion a) {
      assertions_.push_back(std::move(a));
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

    /// True when `other` has the same definition and the name is the only
    /// possible difference.
    bool
    same_definition(const complex_type& other) const {
      return final_controls_ == other.final_controls_ &&
             block_controls_ == other.block_controls_ &&
             abstract_ == other.abstract_ && mixed_ == other.mixed_ &&
             content_ == other.content_ && attributes_ == other.attributes_ &&
             attribute_group_refs_ == other.attribute_group_refs_ &&
             attribute_wildcard_ == other.attribute_wildcard_ &&
             open_content_ == other.open_content_ &&
             assertions_ == other.assertions_;
    }

    bool
    operator==(const complex_type& other) const {
      return name_ == other.name_ && anonymous_ == other.anonymous_ &&
             same_definition(other);
    }
  };

} // namespace xb
