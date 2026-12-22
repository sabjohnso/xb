#include "schema_index.hpp"

#include <algorithm>
#include <variant>

namespace xb::validation::detail {

  namespace {

    const std::string no_namespace;
    const std::vector<const element_decl*> no_members;

    template <typename T>
    const T*
    find_in(const std::unordered_map<qname, const T*>& table,
            const qname& name) {
      const auto found = table.find(name);
      return found == table.end() ? nullptr : found->second;
    }

    template <typename T>
    void
    add_to(std::unordered_map<qname, const T*>& table,
           std::unordered_map<const void*, const schema*>& owners,
           const T& part, const schema& owner) {
      table.emplace(part.name(), &part);
      owners.emplace(&part, &owner);
    }

    std::string
    namespace_of(const std::string& entry, const std::string& home) {
      if (entry == "##targetNamespace") {
        return home;
      } else if (entry == "##local") {
        return "";
      } else {
        return entry;
      }
    }

    // The namespaces that notNamespace names.  The tokens ##local and
    // ##targetNamespace are resolved.
    std::vector<std::string>
    excluded_namespaces(const wildcard& wc, const std::string& home) {
      std::vector<std::string> out;
      for (const auto& entry : wc.except_namespaces) {
        out.push_back(namespace_of(entry, home));
      }
      return out;
    }

    std::vector<std::string>
    enumerated_namespaces(const wildcard& wc, const std::string& home) {
      const auto not_allowed = excluded_namespaces(wc, home);
      std::vector<std::string> out;
      for (const auto& entry : wc.namespaces) {
        const auto uri = namespace_of(entry, home);
        const bool excluded = std::find(not_allowed.begin(), not_allowed.end(),
                                        uri) != not_allowed.end();
        if (!excluded) out.push_back(uri);
      }
      return out;
    }

    name_test
    namespace_part(const wildcard& wc, const std::string& home) {
      std::vector<std::string> not_allowed = excluded_namespaces(wc, home);
      if (wc.ns_constraint == wildcard_ns_constraint::enumerated) {
        return name_test::in_namespaces(enumerated_namespaces(wc, home));
      } else if (wc.ns_constraint == wildcard_ns_constraint::other) {
        not_allowed.push_back(home);
        not_allowed.push_back("");
        return name_test::not_in_namespaces(std::move(not_allowed));
      } else if (not_allowed.empty()) {
        return name_test::any_namespace();
      } else {
        return name_test::not_in_namespaces(std::move(not_allowed));
      }
    }

  } // namespace

  schema_index::schema_index(const schema_set& schemas) : schemas_(schemas) {
    for (const auto& s : schemas.schemas()) {
      for (const auto& part : s.simple_types()) {
        add_to(simples_, owners_, part, s);
      }
      for (const auto& part : s.complex_types()) {
        add_to(complexes_, owners_, part, s);
      }
      for (const auto& part : s.elements()) {
        add_to(elements_, owners_, part, s);
        if (part.substitution_group()) {
          members_[*part.substitution_group()].push_back(&part);
          for (const auto& head : part.additional_heads())
            members_[head].push_back(&part);
        }
      }
      for (const auto& part : s.attributes()) {
        add_to(attributes_, owners_, part, s);
      }
      for (const auto& part : s.model_group_defs()) {
        add_to(groups_, owners_, part, s);
      }
      for (const auto& part : s.attribute_group_defs()) {
        add_to(attribute_groups_, owners_, part, s);
      }
    }
  }

  const simple_type*
  schema_index::simple(const qname& name) const {
    return find_in(simples_, name);
  }

  const complex_type*
  schema_index::complex(const qname& name) const {
    return find_in(complexes_, name);
  }

  const element_decl*
  schema_index::element(const qname& name) const {
    return find_in(elements_, name);
  }

  const attribute_decl*
  schema_index::attribute(const qname& name) const {
    return find_in(attributes_, name);
  }

  const model_group_def*
  schema_index::group(const qname& name) const {
    return find_in(groups_, name);
  }

  const attribute_group_def*
  schema_index::attribute_group(const qname& name) const {
    return find_in(attribute_groups_, name);
  }

  const std::vector<const element_decl*>&
  schema_index::members_of(const qname& head) const {
    const auto found = members_.find(head);
    return found == members_.end() ? no_members : found->second;
  }

  const schema*
  schema_index::schema_of(const void* part) const {
    const auto found = owners_.find(part);
    return found == owners_.end() ? nullptr : found->second;
  }

  const std::string&
  schema_index::home_namespace(const void* part) const {
    const schema* owner = schema_of(part);
    return owner == nullptr ? no_namespace : owner->target_namespace();
  }

  const schema_set&
  schema_index::schemas() const {
    return schemas_;
  }

  qname
  base_name_of(const complex_type& type) {
    const auto* complex = std::get_if<complex_content>(&type.content().detail);
    const auto* simple = std::get_if<simple_content>(&type.content().detail);
    if (complex != nullptr) {
      return complex->base_type_name;
    } else if (simple != nullptr) {
      return simple->base_type_name;
    } else {
      return qname();
    }
  }

  name_test
  wildcard_name_test(const wildcard& wc, const std::string& home) {
    return namespace_part(wc, home).excluding(wc.except_names);
  }

} // namespace xb::validation::detail
