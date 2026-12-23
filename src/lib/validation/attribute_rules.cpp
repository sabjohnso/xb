#include "attribute_rules.hpp"
#include <xb/namespace_uri.hpp>

#include "common_names.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>

namespace xb::validation::detail {

  namespace {

    bool
    contains(const std::vector<qname>& names, const qname& name) {
      return std::find(names.begin(), names.end(), name) != names.end();
    }

    bool
    is_extension(const complex_type& type) {
      const auto* complex =
          std::get_if<complex_content>(&type.content().detail);
      const auto* simple = std::get_if<simple_content>(&type.content().detail);
      return complex != nullptr
                 ? complex->derivation == derivation_method::extension
                 : simple != nullptr &&
                       simple->derivation == derivation_method::extension;
    }

    class declaration_walker {
    public:
      explicit declaration_walker(const schema_index& index) : index_(index) {}

      declared_attributes
      declared_by(const complex_type& type) {
        declared_attributes out;
        add_own(type.attributes(), type.attribute_group_refs(),
                type.attribute_wildcard(), index_.home_namespace(&type), out);
        return out;
      }

    private:
      void
      add_own(const std::vector<attribute_use>& uses,
              const std::vector<attribute_group_ref>& refs,
              const std::optional<wildcard>& wc, const std::string& home,
              declared_attributes& out) {
        out.uses.insert(out.uses.end(), uses.begin(), uses.end());
        if (wc) intersect_with(*wc, home, out);
        for (const auto& ref : refs)
          add_group(ref.ref, out);
      }

      // Adds a wildcard to the intersection.  The first wildcard gives the
      // processContents.
      static void
      intersect_with(const wildcard& wc, const std::string& home,
                     declared_attributes& out) {
        if (!out.wildcard) {
          out.wildcard = attribute_wildcard{{}, wc.process};
        }
        out.wildcard->all_of.push_back(wildcard_name_test(wc, home));
      }

      void
      add_group(const qname& name, declared_attributes& out) {
        const attribute_group_def* group = index_.attribute_group(name);
        if (group == nullptr) {
          throw std::invalid_argument("The attribute group " + describe(name) +
                                      " is not defined.");
        } else if (contains(active_, name)) {
          throw std::invalid_argument("The attribute group " + describe(name) +
                                      " contains itself.");
        } else {
          active_.push_back(name);
          add_own(group->attributes(), group->attribute_group_refs(),
                  group->attribute_wildcard(), index_.home_namespace(group),
                  out);
          active_.pop_back();
        }
      }

      const schema_index& index_;
      std::vector<qname> active_;
    };

  } // namespace

  attribute_compiler::attribute_compiler(const schema_index& index,
                                         type_checkers& checkers)
      : index_(index), checkers_(checkers) {}

  attribute_rules
  attribute_compiler::compile(const complex_type& type) {
    std::vector<const complex_type*> active;
    return compile_with(type, active);
  }

  std::optional<attribute_rule>
  attribute_compiler::rule_for(const attribute_use& use) {
    if (!use.prohibited) {
      // Only a reference takes the declaration of a global attribute.  A
      // local attribute without a type has the type xs:anySimpleType.
      const attribute_decl* global =
          use.is_reference ? index_.attribute(use.name) : nullptr;
      qname type = global != nullptr ? global->type_name() : use.type_name;
      if (type.local_name().empty())
        type = qname(namespace_uri::xsd, "anySimpleType");
      attribute_rule rule;
      rule.name = use.name;
      rule.value = checkers_.value_of(type);
      rule.required = use.required;
      const bool inherited = global && !use.fixed_value && !use.default_value;
      rule.namespaces = inherited ? global->namespaces() : use.namespaces;
      rule.default_value =
          inherited ? global->default_value() : use.default_value;
      rule.fixed = use.fixed_value;
      if (!rule.fixed && global != nullptr) rule.fixed = global->fixed_value();
      return rule;
    } else {
      return std::nullopt;
    }
  }

  void
  attribute_compiler::add_declared(const declared_attributes& declared,
                                   attribute_rules& out,
                                   std::vector<qname>& mentioned) {
    for (const auto& use : declared.uses) {
      if (!contains(mentioned, use.name)) {
        mentioned.push_back(use.name);
        auto rule = rule_for(use);
        if (rule) {
          out.allowed.push_back(std::move(*rule));
        } else {
          out.prohibited.push_back(use.name);
        }
      }
    }
    if (declared.wildcard) out.wildcards.push_back(*declared.wildcard);
  }

  // The wildcard of an extension is the union of its own wildcard and the
  // wildcards of the base.  The processContents of the own wildcard is the
  // processContents of the union.  A type with no own wildcard keeps the
  // wildcards of the base without change.
  void
  attribute_compiler::add_base_wildcards(const attribute_rules& base,
                                         attribute_rules& out) {
    const bool has_own = !out.wildcards.empty();
    const process_contents own =
        has_own ? out.wildcards.front().process : process_contents::strict;
    for (auto wildcard : base.wildcards) {
      if (has_own) wildcard.process = own;
      out.wildcards.push_back(std::move(wildcard));
    }
  }

  void
  attribute_compiler::add_inherited(const attribute_rules& base, bool extension,
                                    attribute_rules& out,
                                    const std::vector<qname>& mentioned) {
    for (const auto& rule : base.allowed) {
      if (!contains(mentioned, rule.name)) out.allowed.push_back(rule);
    }
    for (const auto& name : base.prohibited) {
      if (!contains(mentioned, name)) out.prohibited.push_back(name);
    }
    if (extension) add_base_wildcards(base, out);
  }

  attribute_rules
  attribute_compiler::compile_with(const complex_type& type,
                                   std::vector<const complex_type*>& active) {
    if (std::find(active.begin(), active.end(), &type) != active.end()) {
      throw std::invalid_argument("The type " + describe(type.name()) +
                                  " is its own base type.");
    } else {
      active.push_back(&type);
      attribute_rules out;
      std::vector<qname> mentioned;
      add_declared(declaration_walker(index_).declared_by(type), out,
                   mentioned);
      const complex_type* base = index_.complex(base_name_of(type));
      if (base != nullptr) {
        add_inherited(compile_with(*base, active), is_extension(type), out,
                      mentioned);
      }
      active.pop_back();
      return out;
    }
  }

} // namespace xb::validation::detail
