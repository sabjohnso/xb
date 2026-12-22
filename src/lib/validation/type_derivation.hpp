#pragma once

// The derivation of types.
//
// A type is validly derived from another type when xsi:type may name the
// first type for an element of the second type.  The grammar stores, for
// each type, the set of the types that it derives from.  This file gives
// the direct parents that the set is made from.
//
// Meaning.  parents_of(T) is:
//   - for xs:anyType: nothing.
//   - for a built-in simple type: its base type in XSD (for example
//     xs:int has the parent xs:long).  The list types, and xs:anyAtomicType,
//     have the parent xs:anySimpleType.  xs:anySimpleType has xs:anyType.
//   - for a complex type: its base type, or xs:anyType when it has none.
//   - for a simple type of a schema: its base type for a restriction, or
//     xs:anySimpleType for a list and for a union.
//   - for each type that a union names as a member: the union also.
// So T is validly derived from D exactly when D is T, or D is reached from
// T by parents_of (the closure).  Each chain ends at xs:anyType.

#include "schema_index.hpp"

#include <xb/qname.hpp>

#include <unordered_map>
#include <vector>

namespace xb::validation::detail {

  /// The names of all built-in simple types, with xs:anySimpleType and
  /// xs:anyAtomicType.  (xs:anyType is not in the list.)
  const std::vector<qname>&
  built_in_type_names();

  /// The name of xs:anyType.
  const qname&
  any_type_name();

  class type_derivation {
  public:
    explicit type_derivation(const schema_index& index);

    bool
    extension(const qname& type) const;
    void
    check_final() const;
    qname
    element_type(const element_decl& decl) const;
    bool
    can_substitute(const element_decl& head, const element_decl& member) const;

    /// The direct parents of the type `name`.
    std::vector<qname>
    parents_of(const qname& name) const;

  private:
    const schema_index& index_;
    /// The unions that name a type as a member.
    std::unordered_map<qname, std::vector<qname>> unions_of_;
  };

} // namespace xb::validation::detail
