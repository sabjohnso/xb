#include "type_checkers.hpp"
#include <xb/namespace_uri.hpp>

#include "common_names.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace xb::validation::detail {

  namespace {

    const std::string synthetic_namespace = "urn:xb:validation:content";
    constexpr std::size_t role_depth_limit = 64;

    // The role of one of the three built-in types that matter, or none.
    id_role
    builtin_role(const qname& name) {
      if (name.namespace_uri() != namespace_uri::xsd) {
        return id_role::none;
      } else if (name.local_name() == "ID") {
        return id_role::id;
      } else if (name.local_name() == "IDREF") {
        return id_role::idref;
      } else if (name.local_name() == "IDREFS") {
        return id_role::idrefs;
      } else {
        return id_role::none;
      }
    }

    schema
    all_simple_types(const schema_index& index) {
      schema all;
      for (const auto& s : index.schemas().schemas()) {
        for (const auto& type : s.simple_types())
          all.add_simple_type(type);
      }
      return all;
    }

  } // namespace

  type_checkers::type_checkers(const schema_index& index,
                               const simple_type_options& options)
      : index_(index), options_(options) {
    // This is a projection of the existing component index. Reindexing a
    // subset would lose the owners of inline types and change their keys.
    universe_.schemas().push_back(all_simple_types(index));
  }

  const simple_type*
  type_checkers::find_simple(const qname& name) const {
    const auto made = synthetic_types_.find(name);
    if (made != synthetic_types_.end()) {
      return &made->second;
    } else {
      return index_.simple(name);
    }
  }

  id_role
  type_checkers::role_of(const qname& name) const {
    id_role role = builtin_role(name);
    const simple_type* type = find_simple(name);
    qname current = name;
    for (std::size_t step = 0;
         role == id_role::none && type != nullptr && step < role_depth_limit;
         ++step) {
      if (type->variety() == simple_type_variety::list) {
        const bool of_idref =
            type->item_type_name() &&
            builtin_role(*type->item_type_name()) == id_role::idref;
        role = of_idref ? id_role::idrefs : id_role::none;
        type = nullptr;
      } else if (type->variety() == simple_type_variety::union_type) {
        type = nullptr;
      } else {
        current = type->base_type_name();
        role = builtin_role(current);
        type = find_simple(current);
      }
    }
    return role;
  }

  std::size_t
  type_checkers::value_of(const qname& name) {
    const auto known = by_name_.find(name);
    if (known != by_name_.end()) {
      return known->second;
    } else {
      auto checker = compile_simple_type(universe_, name, options_);
      rules_.push_back(value_rule{std::move(checker), role_of(name)});
      by_name_.emplace(name, rules_.size() - 1);
      return rules_.size() - 1;
    }
  }

  qname
  type_checkers::synthetic_type(const complex_type& type, const qname& base,
                                const facet_set& facets) {
    const auto known = synthetic_.find(&type);
    if (known != synthetic_.end()) {
      return known->second;
    } else {
      const qname name(synthetic_namespace, type.name().namespace_uri() + '|' +
                                                type.name().local_name());
      simple_type made(name, simple_type_variety::atomic, base, facets);
      universe_.schemas().front().add_simple_type(made);
      synthetic_types_.emplace(name, std::move(made));
      synthetic_.emplace(&type, name);
      return name;
    }
  }

  qname
  type_checkers::value_type_of(const complex_type& type,
                               std::vector<const complex_type*>& active) {
    const auto* content = std::get_if<simple_content>(&type.content().detail);
    if (content == nullptr) {
      throw std::invalid_argument("The type " + describe(type.name()) +
                                  " has no simple content.");
    } else if (std::find(active.begin(), active.end(), &type) != active.end()) {
      throw std::invalid_argument("The type " + describe(type.name()) +
                                  " is its own base type.");
    } else {
      active.push_back(&type);
      const complex_type* base = index_.complex(content->base_type_name);
      const qname inner = base != nullptr ? value_type_of(*base, active)
                                          : content->base_type_name;
      active.pop_back();
      return content->facets == facet_set{}
                 ? inner
                 : synthetic_type(type, inner, content->facets);
    }
  }

  std::size_t
  type_checkers::value_of(const complex_type& type) {
    std::vector<const complex_type*> active;
    return value_of(value_type_of(type, active));
  }

  std::vector<value_rule>
  type_checkers::take_rules() {
    return std::move(rules_);
  }

} // namespace xb::validation::detail
