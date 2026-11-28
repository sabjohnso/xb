#include "type_derivation.hpp"

#include "common_names.hpp"

#include <array>
#include <string_view>
#include <utility>

namespace xb::validation::detail {

  namespace {

    struct built_in_parent {
      std::string_view name;
      std::string_view parent;
    };

    constexpr std::array built_in_parents = {
        built_in_parent{"anySimpleType", "anyType"},
        built_in_parent{"anyAtomicType", "anySimpleType"},
        built_in_parent{"string", "anyAtomicType"},
        built_in_parent{"boolean", "anyAtomicType"},
        built_in_parent{"decimal", "anyAtomicType"},
        built_in_parent{"float", "anyAtomicType"},
        built_in_parent{"double", "anyAtomicType"},
        built_in_parent{"duration", "anyAtomicType"},
        built_in_parent{"dateTime", "anyAtomicType"},
        built_in_parent{"time", "anyAtomicType"},
        built_in_parent{"date", "anyAtomicType"},
        built_in_parent{"gYearMonth", "anyAtomicType"},
        built_in_parent{"gYear", "anyAtomicType"},
        built_in_parent{"gMonthDay", "anyAtomicType"},
        built_in_parent{"gDay", "anyAtomicType"},
        built_in_parent{"gMonth", "anyAtomicType"},
        built_in_parent{"hexBinary", "anyAtomicType"},
        built_in_parent{"base64Binary", "anyAtomicType"},
        built_in_parent{"anyURI", "anyAtomicType"},
        built_in_parent{"QName", "anyAtomicType"},
        built_in_parent{"NOTATION", "anyAtomicType"},
        built_in_parent{"normalizedString", "string"},
        built_in_parent{"token", "normalizedString"},
        built_in_parent{"language", "token"},
        built_in_parent{"Name", "token"},
        built_in_parent{"NCName", "Name"},
        built_in_parent{"ID", "NCName"},
        built_in_parent{"IDREF", "NCName"},
        built_in_parent{"ENTITY", "NCName"},
        built_in_parent{"NMTOKEN", "token"},
        built_in_parent{"IDREFS", "anySimpleType"},
        built_in_parent{"ENTITIES", "anySimpleType"},
        built_in_parent{"NMTOKENS", "anySimpleType"},
        built_in_parent{"integer", "decimal"},
        built_in_parent{"nonPositiveInteger", "integer"},
        built_in_parent{"negativeInteger", "nonPositiveInteger"},
        built_in_parent{"long", "integer"},
        built_in_parent{"int", "long"},
        built_in_parent{"short", "int"},
        built_in_parent{"byte", "short"},
        built_in_parent{"nonNegativeInteger", "integer"},
        built_in_parent{"unsignedLong", "nonNegativeInteger"},
        built_in_parent{"unsignedInt", "unsignedLong"},
        built_in_parent{"unsignedShort", "unsignedInt"},
        built_in_parent{"unsignedByte", "unsignedShort"},
        built_in_parent{"positiveInteger", "nonNegativeInteger"},
        built_in_parent{"dayTimeDuration", "duration"},
        built_in_parent{"yearMonthDuration", "duration"},
        built_in_parent{"dateTimeStamp", "dateTime"}};

    const built_in_parent*
    find_built_in(const qname& name) {
      if (name.namespace_uri() != xs_namespace) {
        return nullptr;
      } else {
        for (const auto& entry : built_in_parents) {
          if (entry.name == name.local_name()) return &entry;
        }
        return nullptr;
      }
    }

    bool
    is_any_type(const qname& name) {
      return name == any_type_name();
    }

    std::vector<qname>
    parents_of_simple(const simple_type& type) {
      const bool restriction = type.variety() == simple_type_variety::atomic &&
                               !type.base_type_name().local_name().empty();
      return {restriction ? type.base_type_name()
                          : qname(xs_namespace, "anySimpleType")};
    }

    std::vector<qname>
    parents_of_complex(const complex_type& type) {
      const qname base = base_name_of(type);
      return {base.local_name().empty() ? any_type_name() : base};
    }

  } // namespace

  const qname&
  any_type_name() {
    static const qname name(xs_namespace, "anyType");
    return name;
  }

  const std::vector<qname>&
  built_in_type_names() {
    static const std::vector<qname> names = [] {
      std::vector<qname> all;
      for (const auto& entry : built_in_parents) {
        all.emplace_back(xs_namespace, std::string(entry.name));
      }
      return all;
    }();
    return names;
  }

  type_derivation::type_derivation(const schema_index& index) : index_(index) {
    for (const auto& s : index.schemas().schemas()) {
      for (const auto& type : s.simple_types()) {
        for (const auto& member : type.member_type_names()) {
          unions_of_[member].push_back(type.name());
        }
      }
    }
  }

  std::vector<qname>
  type_derivation::parents_of(const qname& name) const {
    std::vector<qname> parents;
    const auto* built_in = find_built_in(name);
    if (is_any_type(name)) {
      // xs:anyType has no parent.
    } else if (built_in != nullptr) {
      parents.emplace_back(xs_namespace, std::string(built_in->parent));
    } else if (const auto* complex = index_.complex(name)) {
      parents = parents_of_complex(*complex);
    } else if (const auto* simple = index_.simple(name)) {
      parents = parents_of_simple(*simple);
    }
    const auto unions = unions_of_.find(name);
    if (unions != unions_of_.end()) {
      parents.insert(parents.end(), unions->second.begin(),
                     unions->second.end());
    }
    return parents;
  }

} // namespace xb::validation::detail
