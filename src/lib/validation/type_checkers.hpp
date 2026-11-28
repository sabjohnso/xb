#pragma once

// The table of the simple-type checkers of a grammar.
//
// A value_rule is a simple_type_checker with the role that the type has in
// the ID tables of a document.  The table gives each simple type one index.
// The compiler asks for the index of a named simple type, or of the value
// type of a complex type with simple content.
//
// The checker compiles a named simple type of a schema_set.  The facets of
// a simpleContent restriction have no name in the schema.  So the table
// keeps a private copy of all simple types (a "universe"), and it adds a
// synthetic simple type for each such restriction.

#include "schema_index.hpp"

#include <xb/qname.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/simple_type_checker.hpp>

#include <cstddef>
#include <unordered_map>
#include <vector>

namespace xb::validation::detail {

  /// The role of a simple type in the ID tables of a document.
  enum class id_role : unsigned char { none, id, idref, idrefs };

  /// A checker, and the role of its type.
  struct value_rule {
    simple_type_checker checker;
    id_role role = id_role::none;
  };

  class type_checkers {
  public:
    type_checkers(const schema_index& index,
                  const simple_type_options& options);

    /// The index of the rule for the simple type `name`.
    /// @throws std::invalid_argument when the checker cannot compile it.
    std::size_t
    value_of(const qname& name);

    /// The index of the rule for the text of a complex type with simple
    /// content.  The facets of the restrictions on the way are included.
    /// @throws std::invalid_argument for a cycle or a missing base type.
    std::size_t
    value_of(const complex_type& type);

    /// The rule table.  After this call the object is empty.
    std::vector<value_rule>
    take_rules();

  private:
    qname
    value_type_of(const complex_type& type,
                  std::vector<const complex_type*>& active);

    qname
    synthetic_type(const complex_type& type, const qname& base,
                   const facet_set& facets);

    id_role
    role_of(const qname& name) const;

    const simple_type*
    find_simple(const qname& name) const;

    const schema_index& index_;
    simple_type_options options_;
    schema_set universe_;
    std::unordered_map<qname, std::size_t> by_name_;
    std::unordered_map<const complex_type*, qname> synthetic_;
    std::unordered_map<qname, simple_type> synthetic_types_;
    std::vector<value_rule> rules_;
  };

} // namespace xb::validation::detail
