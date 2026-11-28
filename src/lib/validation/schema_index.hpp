#pragma once

// The compiler of the grammar looks up the parts of a schema set many
// times.  schema_set::find_* scans the schemas, so the compiler builds
// hash tables one time.  The index also knows the schema of each part,
// because the target namespace of that schema decides the meaning of a
// wildcard.

#include <xb/qname.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/name_test.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace xb::validation::detail {

  class schema_index {
  public:
    explicit schema_index(const schema_set& schemas);

    const simple_type*
    simple(const qname& name) const;

    const complex_type*
    complex(const qname& name) const;

    const element_decl*
    element(const qname& name) const;

    const attribute_decl*
    attribute(const qname& name) const;

    const model_group_def*
    group(const qname& name) const;

    const attribute_group_def*
    attribute_group(const qname& name) const;

    /// The elements that name `head` as their substitution group.
    const std::vector<const element_decl*>&
    members_of(const qname& head) const;

    /// The target namespace of the schema that holds `part` (a pointer
    /// from one of the lookups above), or "" when it is unknown.
    const std::string&
    home_namespace(const void* part) const;

    /// The schema that holds `part`, or nullptr.
    const schema*
    schema_of(const void* part) const;

    const schema_set&
    schemas() const;

  private:
    template <typename T>
    using table = std::unordered_map<qname, const T*>;

    const schema_set& schemas_;
    table<simple_type> simples_;
    table<complex_type> complexes_;
    table<element_decl> elements_;
    table<attribute_decl> attributes_;
    table<model_group_def> groups_;
    table<attribute_group_def> attribute_groups_;
    std::unordered_map<qname, std::vector<const element_decl*>> members_;
    std::unordered_map<const void*, const schema*> owners_;
  };

  /// The name of the base type of a complex type, or an empty name when
  /// the type has no base type.
  qname
  base_name_of(const complex_type& type);

  /// The name_test of a wildcard.  `home` is the target namespace of the
  /// schema that holds the wildcard.  It gives the meaning of ##other,
  /// ##targetNamespace and ##local.
  name_test
  wildcard_name_test(const wildcard& wc, const std::string& home);

} // namespace xb::validation::detail
