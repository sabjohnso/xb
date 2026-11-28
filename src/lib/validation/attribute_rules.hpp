#pragma once

// The attributes that a complex type allows.
//
// Meaning.  attributes(T) is made from four sources:
//   - the attributes that T declares, and the attributes of its attribute
//     groups (also the nested groups),
//   - the attributes of the base type, when T derives from a complex type
//     (extension or restriction, complex content or simple content).
// A declared attribute hides the attribute of the base type with the same
// name.  A prohibited attribute (see attribute_use::prohibited) is not
// allowed, and it hides the base attribute too.  The parser records an
// attribute reference as an attribute without a type.  So an attribute
// without a type takes the type and the fixed value of the global attribute
// of that name, when the schema has one.  Without a global attribute, it is
// prohibited, or it has the type xs:anySimpleType when it is required.
//
// Attribute wildcards.  The wildcard of a type is the intersection of its
// own wildcard and the wildcards of its attribute groups (the nested
// groups too).  An extension gets the wildcard of its base type and its own
// (a union: a name needs to match one of them).  A restriction gets its own
// only.

#include "grammar_model.hpp"
#include "schema_index.hpp"
#include "type_checkers.hpp"

#include <optional>
#include <vector>

namespace xb::validation::detail {

  /// The attributes that a type or a group declares, with the attributes of
  /// its nested groups.
  struct declared_attributes {
    std::vector<attribute_use> uses;
    /// The wildcard of the type or the group: the intersection of the
    /// wildcards of the type (or group) and of its attribute groups.  Its
    /// processContents is the one of the first wildcard, and the own
    /// wildcard comes before the wildcards of the groups.
    std::optional<attribute_wildcard> wildcard;
  };

  class attribute_compiler {
  public:
    attribute_compiler(const schema_index& index, type_checkers& checkers);

    /// @throws std::invalid_argument for an unresolved attribute group, a
    ///         cycle of attribute groups or base types, or a type that the
    ///         checkers cannot compile.
    attribute_rules
    compile(const complex_type& type);

  private:
    attribute_rules
    compile_with(const complex_type& type,
                 std::vector<const complex_type*>& active);

    std::optional<attribute_rule>
    rule_for(const attribute_use& use);

    void
    add_declared(const declared_attributes& declared, attribute_rules& out,
                 std::vector<qname>& mentioned);

    static void
    add_base_wildcards(const attribute_rules& base, attribute_rules& out);

    static void
    add_inherited(const attribute_rules& base, bool extension,
                  attribute_rules& out, const std::vector<qname>& mentioned);

    const schema_index& index_;
    type_checkers& checkers_;
  };

} // namespace xb::validation::detail
