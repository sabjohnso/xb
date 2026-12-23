#pragma once

#include <xb/cpp_code.hpp>
#include <xb/namespace_uri.hpp>
#include <xb/naming.hpp>
#include <xb/schema_set.hpp>
#include <xb/type_map.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace xb {

  // Field plan: the single source of truth for how schema content maps
  // to C++ struct fields.  Computed once during type generation and
  // consumed by read/write function generators.
  //
  // This exists to prevent the type generator and serialization generators
  // from making independent (and potentially divergent) naming and
  // cardinality decisions.

  enum class field_cardinality { required, optional, repeating };

  // One alternative within a choice field.
  struct choice_alternative {
    qname xml_name;       // element name that selects this alternative
    qname type_name;      // XSD type of this alternative
    std::string cpp_type; // resolved C++ type (may include unique_ptr)
    bool is_complex = false;
    bool is_cycle_type = false;
    bool is_element_ref = false;
    bool is_abstract = false;
    // For abstract elements expanded into substitution group members:
    std::vector<choice_alternative> sub_members;
  };

  struct field_plan_entry;

  // A member of the repetition struct of a repeated group: a particle of
  // the group that is a field of the struct.  `choice_index` is the index of
  // the choice among the choices of the struct, or -1 for another member.
  struct group_member {
    const particle* member = nullptr;
    int choice_index = -1;
  };

  // The plan of a repeated sequence or all group, as the generator of the
  // types decided it.  The particle that repeats the group is the key: the
  // read and write generators find the plan with it.
  struct repetition_plan {
    const particle* repeating_particle = nullptr;
    compositor_kind compositor = compositor_kind::sequence;
    std::string field_name;        // the field of the type: a vector of structs
    std::string struct_name;       // the struct of one repetition
    std::vector<cpp_field> fields; // the fields of one repetition
    std::vector<group_member> members;
    // The plan of the repetition struct: the entries of its choices.
    std::vector<field_plan_entry> plan;
  };

  // One entry in a field plan — maps to one field in the generated struct.
  struct field_plan_entry {
    std::string cpp_field_name; // "choice", "annotation", "name", etc.
    std::string cpp_type;       // full C++ type including wrappers
    field_cardinality cardinality;

    // For element fields (non-choice sequence members):
    qname xml_name;      // element name
    qname xsd_type_name; // XSD type
    bool is_complex = false;
    bool is_cycle_type = false;

    // For choice fields:
    std::vector<choice_alternative> alternatives;

    // For attribute fields:
    bool is_attribute = false;
    bool is_required = false;

    // For the field of a repeated sequence or all group: a vector of one
    // struct per repetition.
    std::optional<repetition_plan> repetition;
  };

  using field_plan = std::vector<field_plan_entry>;

  struct type_resolver {
    const schema_set& schemas;
    const type_map& types;
    const codegen_options& options;
    const std::string& current_ns;
    std::set<std::string>& referenced_namespaces;
    const std::map<std::string, std::string>* union_variant_map = nullptr;
    const std::set<qname>* cycle_types = nullptr;
    const std::set<std::string>* all_namespaces = nullptr;
    const std::set<std::string>* schema_type_names = nullptr;
    const std::map<std::string, std::string>* type_rename_map = nullptr;

    // The same resolver with other options.  The caller keeps `other`
    // alive.  This is the only place that lists all the members, so a new
    // member cannot be lost in a copy.
    type_resolver
    with_options(const codegen_options& other) const {
      return {schemas,
              types,
              other,
              current_ns,
              referenced_namespaces,
              union_variant_map,
              cycle_types,
              all_namespaces,
              schema_type_names,
              type_rename_map};
    }

    bool
    is_cycle_type(const qname& type_name) const {
      return cycle_types && cycle_types->count(type_name) > 0;
    }

    std::string
    type_name(const std::string& xml_local_name) const {
      // Check if this type was renamed to avoid C++ name collisions
      if (type_rename_map) {
        auto it = type_rename_map->find(xml_local_name);
        if (it != type_rename_map->end()) return it->second;
      }
      return apply_naming(xml_local_name, naming_category::type_,
                          options.naming);
    }

    std::string
    field_name(const std::string& xml_local_name,
               const std::string& enclosing_type = {}) const {
      auto name =
          apply_naming(xml_local_name, naming_category::field, options.naming);
      if (schema_type_names && name != enclosing_type &&
          schema_type_names->count(name))
        name += '_';
      return name;
    }

    std::string
    enum_value_name(const std::string& xml_value) const {
      return apply_naming(xml_value, naming_category::enum_value,
                          options.naming);
    }

    bool
    is_wrapped() const {
      return options.encapsulation == encapsulation_mode::wrapped;
    }

    // Build a field access expression: "value.field" for raw structs,
    // "value.field()" for wrapped classes.
    std::string
    field_access(const std::string& var, const std::string& field) const {
      if (is_wrapped()) return var + "." + field + "()";
      return var + "." + field;
    }

    // Generate a for-loop header for iterating over a sequence field.
    // Raw mode:    "for (const auto& VAR : value.field) {\n"
    // Wrapped:     "for (auto VAR_it = value.field_begin(); ...
    //               VAR_it != value.field_end(); ++VAR_it) {\n"
    //              "  const auto& VAR = *VAR_it;\n"
    std::string
    sequence_for_begin(const std::string& var, const std::string& field,
                       const std::string& item_var) const {
      if (is_wrapped()) {
        std::string it = item_var + "_it";
        return "for (auto " + it + " = " + var + "." + field + "_begin(); " +
               it + " != " + var + "." + field + "_end(); ++" + it + ") {\n" +
               "    const auto& " + item_var + " = *" + it + ";\n";
      }
      return "for (const auto& " + item_var + " : " + var + "." + field +
             ") {\n";
    }

    // Generate field_size expression.
    // Raw mode:    "value.field.size()"
    // Wrapped:     "value.field_size()"
    std::string
    field_size(const std::string& var, const std::string& field) const {
      if (is_wrapped()) return var + "." + field + "_size()";
      return var + "." + field + ".size()";
    }

    std::string
    qualify_fn(const std::string& prefix, const qname& qn) const {
      std::string fn = prefix + type_name(qn.local_name());
      return qualify_call(fn, qn);
    }

    // Qualify an arbitrary function name with the namespace from a qname.
    // Unlike qualify_fn, this does not embed the type name into the function
    // name — use it for functions like to_string and format whose names are
    // independent of the type.
    std::string
    qualify_call(const std::string& fn_name, const qname& qn) const {
      if (!qn.namespace_uri().empty() && qn.namespace_uri() != current_ns) {
        std::string ns = resolve_namespace(qn.namespace_uri());
        if (!ns.empty()) return ns + "::" + fn_name;
      }
      return fn_name;
    }

    std::string
    resolve(const qname& type_name) const {
      if (type_name.namespace_uri().empty() && type_name.local_name().empty())
        return "std::string";

      if (type_name.namespace_uri() == namespace_uri::xsd) {
        if (auto* mapping = types.find(type_name.local_name()))
          return mapping->cpp_type;
      }

      if (auto* st = schemas.find_simple_type(type_name)) {
        if (!type_name.namespace_uri().empty() &&
            type_name.namespace_uri() != current_ns)
          return qualify(type_name);

        if (!st->facets().enumeration.empty()) return qualify(type_name);

        if (st->variety() == simple_type_variety::list &&
            st->item_type_name().has_value())
          return "std::vector<" + resolve(st->item_type_name().value()) + ">";

        if (st->variety() == simple_type_variety::union_type) {
          std::string result = "std::variant<";
          bool first = true;
          for (const auto& member : st->member_type_names()) {
            if (!first) result += ", ";
            result += resolve(member);
            first = false;
          }
          return result + ">";
        }

        return resolve(st->base_type_name());
      }

      if (schemas.find_complex_type(type_name)) return qualify(type_name);

      if (auto* mapping = types.find(type_name.local_name()))
        return mapping->cpp_type;

      return this->type_name(type_name.local_name());
    }

    std::string
    qualify(const qname& qn) const {
      std::string name = type_name(qn.local_name());

      if (!qn.namespace_uri().empty() && qn.namespace_uri() != current_ns) {
        referenced_namespaces.insert(qn.namespace_uri());
        std::string ns = resolve_namespace(qn.namespace_uri());
        if (!ns.empty()) return ns + "::" + name;
      }

      return name;
    }

  private:
    std::string
    resolve_namespace(const std::string& ns_uri) const {
      if (options.ns_style == namespace_style::short_name && all_namespaces)
        return default_namespace_for(ns_uri, *all_namespaces, options);
      return cpp_namespace_for(ns_uri, options);
    }
  };

} // namespace xb
