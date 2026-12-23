#include "type_derivation.hpp"
#include <xb/namespace_uri.hpp>

#include "common_names.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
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
      if (name.namespace_uri() != namespace_uri::xsd) {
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
                          : qname(namespace_uri::xsd, "anySimpleType")};
    }

    std::vector<qname>
    parents_of_complex(const complex_type& type) {
      const qname base = base_name_of(type);
      return {base.local_name().empty() ? any_type_name() : base};
    }

  } // namespace

  const qname&
  any_type_name() {
    static const qname name(namespace_uri::xsd, "anyType");
    return name;
  }

  const std::vector<qname>&
  built_in_type_names() {
    static const std::vector<qname> names = [] {
      std::vector<qname> all;
      for (const auto& entry : built_in_parents) {
        all.emplace_back(namespace_uri::xsd, std::string(entry.name));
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

  bool
  type_derivation::extension(const qname& name) const {
    if (const auto* type = index_.complex(name)) {
      const auto& content = type->content().detail;
      if (const auto* sc = std::get_if<simple_content>(&content))
        return sc->derivation == derivation_method::extension;
      if (const auto* cc = std::get_if<complex_content>(&content))
        return cc->derivation == derivation_method::extension;
    }
    return false;
  }

  void
  type_derivation::check_final() const {
    for (const auto& s : index_.schemas().schemas()) {
      for (const auto& member : s.elements()) {
        auto check = [&](const qname& name) {
          if (const auto* head = index_.element(name);
              head && (head->final_controls().extension ||
                       head->final_controls().restriction))
            (void)can_substitute(*head, member);
        };
        if (member.substitution_group()) check(*member.substitution_group());
        for (const auto& name : member.additional_heads())
          check(name);
      }
      for (const auto& t : s.complex_types()) {
        const auto name = base_name_of(t);
        const auto* base = index_.complex(name);
        const auto* simple = index_.simple(name);
        const auto limits = base     ? base->final_controls()
                            : simple ? simple->final_controls()
                                     : derivation_controls{};
        if (extension(t.name()) ? limits.extension : limits.restriction)
          throw std::invalid_argument("Derivation prohibited by final on " +
                                      describe(name));
      }
      for (const auto& t : s.simple_types()) {
        if (const auto* base = index_.simple(t.base_type_name());
            base && base->final_controls().restriction)
          throw std::invalid_argument("Restriction prohibited by final on " +
                                      describe(base->name()));
        if (t.item_type_name()) {
          const auto* item = index_.simple(*t.item_type_name());
          if (item && item->final_controls().list)
            throw std::invalid_argument("List prohibited by final on " +
                                        describe(item->name()));
        }
        for (const auto& name : t.member_type_names()) {
          if (const auto* member = index_.simple(name);
              member && member->final_controls().union_type)
            throw std::invalid_argument("Union prohibited by final on " +
                                        describe(name));
        }
      }
    }
  }

  qname
  type_derivation::element_type(const element_decl& decl) const {
    const element_decl* current = &decl;
    std::unordered_set<const element_decl*> visited;
    while (current->inherits_head_type() && current->substitution_group()) {
      if (!visited.insert(current).second)
        throw std::invalid_argument("Cyclic substitution group for " +
                                    describe(decl.name()));
      const auto& name = *current->substitution_group();
      current = index_.element(name);
      if (!current)
        throw std::invalid_argument("Unknown substitution head " +
                                    describe(name));
    }
    return current->type_name();
  }

  bool
  type_derivation::can_substitute(const element_decl& head,
                                  const element_decl& member) const {
    const auto& block = head.block_controls();
    const auto& final = head.final_controls();
    bool prohibited = block.substitution;
    const auto base = element_type(head);
    auto current = element_type(member);
    std::unordered_set<qname> seen;
    while (current != base && seen.insert(current).second) {
      const auto parents = parents_of(current);
      if (parents.empty()) break;
      const auto next =
          std::find(parents.begin(), parents.end(), base) != parents.end()
              ? base
              : parents.front();
      const auto* parent = index_.complex(next);
      const auto excluded =
          parent ? parent->block_controls() : derivation_controls{};
      const bool ext = extension(current);
      if (ext ? final.extension : final.restriction)
        throw std::invalid_argument("Substitution prohibited by final on " +
                                    describe(head.name()));
      if (ext ? (block.extension || excluded.extension)
              : (block.restriction || excluded.restriction))
        prohibited = true;
      current = next;
    }
    return !prohibited && current == base;
  }

  std::vector<qname>
  type_derivation::parents_of(const qname& name) const {
    std::vector<qname> parents;
    const auto* built_in = find_built_in(name);
    if (is_any_type(name)) {
      // xs:anyType has no parent.
    } else if (built_in != nullptr) {
      parents.emplace_back(namespace_uri::xsd, std::string(built_in->parent));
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
