#pragma once

// The data of a compiled grammar.  Only the compiler (grammar.cpp) writes
// it.  The validator (validator.cpp) reads it.
//
// The tables refer to each other by index, so that a recursive schema needs
// no cycle of pointers.

#include "../cta_test.hpp"
#include "type_checkers.hpp"
#include "xpath.hpp"

#include <xb/occurrence.hpp>
#include <xb/qname.hpp>
#include <xb/schema_fwd.hpp>
#include <xb/validation/content_model.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/name_test.hpp>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace xb::validation {

  namespace detail {

    inline constexpr std::size_t none = std::numeric_limits<std::size_t>::max();

    /// One attribute that a type allows.
    struct attribute_rule {
      qname name;
      std::size_t value = none; ///< Index in grammar::impl::values.
      bool required = false;
      std::optional<std::string> default_value;
      std::optional<std::string> fixed;
      value_namespaces namespaces = {};
    };

    /// An attribute wildcard.  It matches a name when each test in `all_of`
    /// matches.  (A type and its attribute groups can each have a wildcard.
    /// The wildcard of the type is the intersection of them.)
    struct attribute_wildcard {
      std::vector<name_test> all_of;
      process_contents process = process_contents::strict;

      bool
      matches(const qname& name) const {
        return std::all_of(
            all_of.begin(), all_of.end(),
            [&](const name_test& test) { return test.matches(name); });
      }
    };

    /// The attributes of a type.  `wildcards` is ordered: the first
    /// wildcard that matches a name decides the processContents.
    struct attribute_rules {
      std::vector<attribute_rule> allowed;
      std::vector<qname> prohibited;
      std::vector<attribute_wildcard> wildcards;
    };

    /// What a validator needs to know about a type.
    struct type_rule {
      std::vector<predicate> assertions;
      qname name;
      /// An abstract complex type is valid only through xsi:type.
      bool is_abstract = false;
      /// The types that this type is validly derived from (restriction,
      /// extension, union membership), the type itself included, and
      /// xs:anyType.  Indices in types.  Sorted.
      std::vector<std::size_t> ancestors;
      derivation_controls block;
      bool by_extension = false;
      std::size_t base = none;
      /// Text is allowed (mixed content, or xs:anyType).
      bool text_allowed = false;
      /// The text is the value of a simple type.  Index in values, or none.
      std::size_t value = none;
      /// Child elements may exist.  False for a simple value.
      bool children_allowed = false;
      /// The children, as a content model with leaf ids.
      content_model model = content_model::epsilon();
      /// The ids of the leaves of the model, in the order of the schema.  Used
      /// for error messages.
      std::vector<std::size_t> leaves;
      attribute_rules attributes;
    };

    /// One alternative of a conditional type assignment: the test
    /// `@attribute = 'value'` (or `!=`) and the type that it selects.  The
    /// meaning of the test is cta_condition::holds().  The attribute is
    /// condition.attribute().
    struct type_alternative_rule {
      std::string source;
      std::optional<cta_condition> condition;
      predicate expression;
      std::size_t type = none; ///< Index in types.
    };

    /// The largest size that a derivative of `model` may have in the
    /// validator.  A model that is valid and not pathological stays below
    /// its own size (a little more for a counter).  A model that grows
    /// beyond this limit is too complex, and the validator stops the work for
    /// the element (see validator.hpp).
    inline std::size_t
    state_size_limit(std::size_t nodes, const grammar_options& options) {
      const auto floor = options.state_size_floor;
      const auto factor = options.state_size_factor;
      constexpr auto max = std::numeric_limits<std::size_t>::max();
      if (factor == 0 || nodes <= (max - floor) / factor)
        return floor + factor * nodes;
      return max;
    }

    /// One element declaration.
    struct element_rule {
      std::vector<identity_constraint> identities;
      qname name;
      /// Index in types.  The type of the element when no alternative
      /// applies: the default alternative, or the declared type.
      std::size_t type = none;
      /// The alternatives with a test, in the order of the schema.
      std::vector<type_alternative_rule> alternatives;
      std::size_t name_id = none;
      derivation_controls block;
      bool nillable = false;
      bool is_abstract = false;
      std::optional<std::string> fixed;
      value_namespaces namespaces = {};
      std::optional<std::string> default_value;
    };

    /// A leaf of a content model: an element or a wildcard.
    struct particle_entry {
      bool is_wildcard = false;
      std::size_t element = none; ///< Index in elements, for an element.
      process_contents process = process_contents::strict; ///< For a wildcard.
      /// For a wildcard: a name that it accepts (see wildcard_witness.hpp), or
      /// no value.  The text of an error uses it.
      std::optional<qname> witness;
    };

  } // namespace detail

  namespace detail {

    /// The one way for the library to read the compiled data of a grammar.
    struct grammar_access {
      static const grammar::impl&
      compiled(const grammar& g) {
        return *g.impl_;
      }
    };

  } // namespace detail

  struct grammar::impl {
    grammar_options options;
    std::unordered_map<qname, std::shared_ptr<const dtd::rules>> dtd_elements;
    std::vector<detail::value_rule> values;
    std::vector<detail::type_rule> types;
    std::vector<detail::element_rule> elements;
    std::vector<detail::particle_entry> particles;
    /// The types by name: the named types of the schemas, the built-in
    /// types, and xs:anyType.  Name to index in types.
    std::unordered_map<qname, std::size_t> type_ids;
    /// Global attributes: name to the rule of the declaration.
    std::unordered_map<qname, detail::attribute_rule> global_attributes;
    /// Global elements: name to index in elements.
    std::unordered_map<qname, std::size_t> global_elements;
    /// A number for each element name that the grammar knows.  The
    /// validator counts the siblings with these numbers.
    std::unordered_map<qname, std::size_t> name_ids;
    /// The rule for an element that a lax wildcard matches and that has no
    /// global declaration.  Its type is xs:anyType, so the children and the
    /// attributes are checked as far as declarations exist.  Index in
    /// elements.
    std::size_t lax_element = detail::none;
  };

} // namespace xb::validation
