#include <xb/namespace_uri.hpp>
#include <xb/validation/grammar.hpp>

#include "../cta_test.hpp"
#include "attribute_rules.hpp"
#include "common_names.hpp"
#include "grammar_model.hpp"
#include "schema_index.hpp"
#include "type_checkers.hpp"
#include "type_derivation.hpp"
#include "wildcard_witness.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace xb::validation {

  namespace {

    using namespace detail;

    bool
    is_any_type(const qname& name) {
      return name.namespace_uri() == namespace_uri::xsd &&
             name.local_name() == "anyType";
    }

    // Combines the models with `join`, from the right: join(m0, join(m1,
    // join(m2, m3))).  `none` is the result for no model.  `join` must be
    // associative, so that the grouping does not change the language.
    //
    // The grouping decides the cost of a derivative.  The derivative of
    // join(first, rest) rebuilds only the nodes above `first`.  With the
    // fold from the right, `first` is a small model, and one child costs a
    // constant number of nodes.  With the fold from the left, the first
    // model is the whole left spine, and one child costs one node for each
    // particle: n children cost O(n^2) nodes.
    template <typename Join>
    content_model
    fold(std::vector<content_model> models, Join join, content_model none) {
      if (models.empty()) {
        return none;
      } else {
        content_model all = std::move(models.back());
        for (std::size_t i = models.size() - 1; i-- > 0;) {
          all = join(std::move(models[i]), std::move(all));
        }
        return all;
      }
    }

    content_model
    any_number_of(content_model body) {
      return content_model::repeat(std::move(body), occurrence{0, unbounded});
    }

    bool
    has_simple_content(const complex_type& type) {
      return std::holds_alternative<simple_content>(type.content().detail);
    }

    // Gives a type its own list of leaves and an empty list of open groups.
    // The destructor puts the outer lists back, also when an exception
    // leaves the scope.  A group that an element reaches through its type
    // is not a cycle of the group.
    class type_scope {
    public:
      type_scope(std::vector<std::size_t>*& leaves,
                 std::vector<qname>& open_groups,
                 std::vector<std::size_t>& own_leaves)
          : leaves_(leaves), open_groups_(open_groups),
            outer_leaves_(std::exchange(leaves, &own_leaves)),
            outer_groups_(std::exchange(open_groups, {})) {}

      type_scope(const type_scope&) = delete;
      type_scope&
      operator=(const type_scope&) = delete;

      ~type_scope() {
        leaves_ = outer_leaves_;
        open_groups_ = std::move(outer_groups_);
      }

    private:
      std::vector<std::size_t>*& leaves_;
      std::vector<qname>& open_groups_;
      std::vector<std::size_t>* outer_leaves_;
      std::vector<qname> outer_groups_;
    };

    // Builds a grammar::impl from a schema set.
    class compiler {
    public:
      compiler(const schema_set& schemas, const grammar_options& options)
          : schemas_(schemas), index_(schemas),
            checkers_(index_, options.simple_types),
            attributes_(index_, checkers_), derivation_(index_) {
        out_.options = options;
      }

      grammar::impl
      build() {
        derivation_.check_final();
        compile_simple_types();
        compile_complex_types();
        compile_built_in_types();
        compile_global_attributes();
        compile_global_elements();
        derive_ancestors();
        // Derivation and element declarations need every rule. Only named
        // types are visible to xsi:type (XSD 1.1 Part 1, 3.3.4.1).
        out_.type_ids = std::move(type_ids_);
        for (const auto& schema : schemas_.schemas()) {
          if (schema.dtd_rules())
            for (const auto& element : schema.elements())
              out_.dtd_elements.emplace(element.name(), schema.dtd_rules());
          for (const auto& type : schema.simple_types())
            if (type.anonymous()) out_.type_ids.erase(type.name());
          for (const auto& type : schema.complex_types())
            if (type.anonymous()) out_.type_ids.erase(type.name());
        }
        out_.values = checkers_.take_rules();
        return std::move(out_);
      }

    private:
      // -- The top level --------------------------------------------------

      void
      compile_simple_types() {
        for (const auto& s : schemas_.schemas()) {
          for (const auto& type : s.simple_types()) {
            (void)type_index(type.name());
          }
        }
      }

      void
      compile_complex_types() {
        for (const auto& s : schemas_.schemas()) {
          for (const auto& type : s.complex_types()) {
            (void)type_index(type.name());
          }
        }
      }

      // The built-in types and xs:anyType are always in the table, so that
      // xsi:type can name them.
      void
      compile_built_in_types() {
        const std::size_t any = type_index(any_type_name());
        for (const auto& name : built_in_type_names()) {
          (void)type_index(name);
        }
        add_lax_element_rule(any);
      }

      // The rule of an element that has no declaration and that a lax
      // wildcard matches.
      void
      add_lax_element_rule(std::size_t any_type) {
        element_rule rule;
        rule.type = any_type;
        rule.nillable = true;
        out_.elements.push_back(std::move(rule));
        out_.lax_element = out_.elements.size() - 1;
      }

      void
      compile_global_attributes() {
        for (const auto& s : schemas_.schemas()) {
          for (const auto& decl : s.attributes()) {
            out_.global_attributes.emplace(decl.name(),
                                           attribute_rule_of(decl));
          }
        }
      }

      attribute_rule
      attribute_rule_of(const attribute_decl& decl) {
        const bool typed = !decl.type_name().local_name().empty();
        attribute_rule rule;
        rule.name = decl.name();
        rule.value = checkers_.value_of(
            typed ? decl.type_name()
                  : qname(namespace_uri::xsd, "anySimpleType"));
        rule.fixed = decl.fixed_value();
        rule.namespaces = decl.namespaces();
        rule.default_value = decl.default_value();
        return rule;
      }

      void
      compile_global_elements() {
        for (const auto& s : schemas_.schemas()) {
          for (const auto& decl : s.elements()) {
            (void)global_rule(decl);
          }
        }
      }

      // -- Derivation -----------------------------------------------------

      void
      derive_ancestors() {
        for (const auto& entry : type_ids_) {
          auto& rule = out_.types[entry.second];
          rule.ancestors = ancestors_of(entry.first);
          rule.by_extension = derivation_.extension(entry.first);
          if (const auto* t = index_.complex(entry.first))
            rule.block = t->block_controls();
          const auto parents = derivation_.parents_of(entry.first);
          if (!parents.empty() && type_ids_.contains(parents.front()))
            rule.base = type_ids_.at(parents.front());
        }
      }

      // The types that `name` derives from, itself included.  Sorted.
      std::vector<std::size_t>
      ancestors_of(const qname& name) const {
        std::vector<qname> pending{name};
        std::vector<std::size_t> found;
        while (!pending.empty()) {
          const qname current = std::move(pending.back());
          pending.pop_back();
          const auto id = type_ids_.find(current);
          const bool new_type =
              id != type_ids_.end() &&
              std::find(found.begin(), found.end(), id->second) == found.end();
          if (new_type) {
            found.push_back(id->second);
            for (auto& parent : derivation_.parents_of(current)) {
              pending.push_back(std::move(parent));
            }
          }
        }
        std::sort(found.begin(), found.end());
        return found;
      }

      // -- Elements -------------------------------------------------------

      std::size_t
      name_id_of(const qname& name) {
        return out_.name_ids.try_emplace(name, out_.name_ids.size())
            .first->second;
      }

      // The rule of a declaration.  The type of the rule is the type that
      // applies when no alternative has a true test.
      element_rule
      make_rule(const element_decl& decl) {
        element_rule rule;
        rule.name = decl.name();
        rule.identities = decl.identities();
        rule.type = fallback_type(decl);
        rule.alternatives = alternatives_of(decl);
        rule.name_id = name_id_of(decl.name());
        rule.block = decl.block_controls();
        rule.nillable = decl.nillable();
        rule.is_abstract = decl.abstract();
        rule.fixed = decl.fixed_value();
        rule.namespaces = decl.namespaces();
        rule.default_value = decl.default_value();
        return rule;
      }

      std::size_t
      add_rule(const element_decl& decl) {
        auto rule = make_rule(decl);
        out_.elements.push_back(std::move(rule));
        return out_.elements.size() - 1;
      }

      // The rule of a global element.  A global element has one rule, and
      // the rule exists before its type compiles, so that a recursive
      // schema ends.
      std::size_t
      global_rule(const element_decl& decl) {
        const auto known = out_.global_elements.find(decl.name());
        if (known != out_.global_elements.end()) {
          return known->second;
        } else {
          const std::size_t slot = out_.elements.size();
          out_.elements.emplace_back();
          out_.global_elements.emplace(decl.name(), slot);
          auto rule = make_rule(decl);
          out_.elements[slot] = std::move(rule);
          return slot;
        }
      }

      // -- Type alternatives ----------------------------------------------

      // The default alternative (the one without a test) replaces the
      // declared type.
      std::size_t
      fallback_type(const element_decl& decl) {
        const auto& all = decl.type_alternatives();
        const auto fallback = std::find_if(
            all.begin(), all.end(),
            [](const type_alternative& alt) { return !alt.test.has_value(); });
        return type_index(fallback != all.end()
                              ? fallback->type_name
                              : derivation_.element_type(decl));
      }

      std::vector<type_alternative_rule>
      alternatives_of(const element_decl& decl) {
        std::vector<type_alternative_rule> rules;
        for (const auto& alt : decl.type_alternatives()) {
          if (alt.test.has_value()) {
            rules.push_back(alternative_rule(decl, alt));
          }
        }
        return rules;
      }

      type_alternative_rule
      alternative_rule(const element_decl& decl, const type_alternative& alt) {
        auto test = parse_cta_test(*alt.test);
        predicate expression;
        if (!test) {
          try {
            expression = compile_predicate(*alt.test);
          } catch (const unsupported_schema&) {
            throw unsupported_schema("The type alternative test '" + *alt.test +
                                     "' of the element " +
                                     describe(decl.name()) +
                                     " is not supported.");
          }
        }
        return type_alternative_rule{*alt.test, std::move(test),
                                     std::move(expression),
                                     type_index(alt.type_name)};
      }

      // -- Leaves ---------------------------------------------------------

      std::size_t
      add_particle(particle_entry entry) {
        out_.particles.push_back(entry);
        const std::size_t id = out_.particles.size() - 1;
        if (leaves_ != nullptr) leaves_->push_back(id);
        return id;
      }

      content_model
      element_leaf(const qname& name, std::size_t element) {
        particle_entry entry;
        entry.element = element;
        return content_model::leaf(name_test::exactly(name),
                                   add_particle(entry));
      }

      content_model
      wildcard_leaf(const wildcard& wc, const std::string& home) {
        const auto test = wildcard_name_test(wc, home);
        particle_entry entry;
        entry.is_wildcard = true;
        entry.process = wc.process;
        entry.witness = witness_of(test, wc, home);
        return content_model::leaf(test, add_particle(entry));
      }

      // -- Content models -------------------------------------------------

      content_model
      group_model(const model_group& group, const std::string& home) {
        // Element Declarations Consistent: a strict or lax wildcard can
        // select a global declaration in place of a like-named particle.
        for (const auto& particle : group.particles()) {
          const auto* wc = std::get_if<wildcard>(&particle.term);
          if (!wc || wc->process == process_contents::skip) continue;
          const auto test = wildcard_name_test(*wc, home);
          for (const auto& part : group.particles()) {
            const auto* decl = std::get_if<element_decl>(&part.term);
            if (decl && test.matches(decl->name())) {
              const auto* global = index_.element(decl->name());
              if (global &&
                  global->type_alternatives() != decl->type_alternatives())
                throw std::invalid_argument(
                    "Inconsistent type alternatives for " +
                    describe(decl->name()));
            }
          }
        }
        std::vector<content_model> parts;
        for (const auto& p : group.particles()) {
          parts.push_back(particle_model(p, home));
        }
        switch (group.compositor()) {
          case compositor_kind::choice:
            return content_model::choice_of(std::move(parts));
          case compositor_kind::all:
          case compositor_kind::interleave:
            return fold(std::move(parts), content_model::interleave,
                        content_model::epsilon());
          case compositor_kind::sequence:
          default:
            return fold(std::move(parts), content_model::sequence,
                        content_model::epsilon());
        }
      }

      content_model
      particle_model(const particle& p, const std::string& home) {
        const auto term = std::visit(
            [&](const auto& t) { return term_model(t, home); }, p.term);
        return content_model::repeat(term, p.occurs);
      }

      content_model
      term_model(const element_decl& decl, const std::string&) {
        return element_leaf(decl.name(), add_rule(decl));
      }

      content_model
      term_model(const element_ref& ref, const std::string&) {
        const element_decl* head = index_.element(ref.ref);
        if (head == nullptr) {
          throw std::invalid_argument("The element " + describe(ref.ref) +
                                      " is not defined.");
        } else {
          return substitution_model(*head);
        }
      }

      content_model
      term_model(const group_ref& ref, const std::string&) {
        const model_group_def* def = index_.group(ref.ref);
        if (def == nullptr) {
          throw std::invalid_argument("The group " + describe(ref.ref) +
                                      " is not defined.");
        } else if (std::find(active_groups_.begin(), active_groups_.end(),
                             ref.ref) != active_groups_.end()) {
          throw std::invalid_argument("The group " + describe(ref.ref) +
                                      " contains itself.");
        } else {
          active_groups_.push_back(ref.ref);
          auto model = group_model(def->group(), index_.home_namespace(def));
          active_groups_.pop_back();
          return model;
        }
      }

      content_model
      term_model(const std::unique_ptr<model_group>& group,
                 const std::string& home) {
        return group ? group_model(*group, home) : content_model::epsilon();
      }

      content_model
      term_model(const wildcard& wc, const std::string& home) {
        return wildcard_leaf(wc, home);
      }

      // The elements that can stand for `head`: the head, when it is not
      // abstract, and the members of its substitution group.
      content_model
      substitution_model(const element_decl& head) {
        std::vector<const element_decl*> heads{&head};
        std::vector<content_model> choices;
        for (std::size_t i = 0; i < heads.size(); ++i) {
          const element_decl& one = *heads[i];
          if (!one.abstract() &&
              (&one == &head || derivation_.can_substitute(head, one))) {
            choices.push_back(element_leaf(one.name(), global_rule(one)));
          }
          for (const element_decl* member : index_.members_of(one.name())) {
            if (std::find(heads.begin(), heads.end(), member) == heads.end()) {
              heads.push_back(member);
            }
          }
        }
        return content_model::choice_of(std::move(choices));
      }

      // -- Types ----------------------------------------------------------

      content_model
      content_of(const complex_type& type) {
        const auto* content =
            std::get_if<complex_content>(&type.content().detail);
        if (content == nullptr) {
          return content_model::epsilon();
        } else if (std::find(active_bases_.begin(), active_bases_.end(),
                             &type) != active_bases_.end()) {
          throw std::invalid_argument("The type " + describe(type.name()) +
                                      " is its own base type.");
        } else {
          active_bases_.push_back(&type);
          auto model = content_with_base(type, *content);
          active_bases_.pop_back();
          return model;
        }
      }

      // An extension has the content of its base followed by its own
      // content.  A restriction has its own content.  An xs:all that extends
      // an xs:all is one all group (XSD 1.1 3.4.2.3.3, clause 4.2.3.3): the
      // particles of both groups can come in any order.
      content_model
      content_with_base(const complex_type& type, const complex_content& cc) {
        const auto own =
            cc.content_model
                ? group_model(*cc.content_model, index_.home_namespace(&type))
                : content_model::epsilon();
        const complex_type* base = index_.complex(cc.base_type_name);
        if (cc.derivation == derivation_method::extension && base != nullptr &&
            !has_simple_content(*base)) {
          auto base_model = content_of(*base);
          return is_all_group(cc.content_model) && is_all_content(*base)
                     ? content_model::interleave(std::move(base_model), own)
                     : content_model::sequence(std::move(base_model), own);
        } else {
          return own;
        }
      }

      bool
      is_all_group(const std::optional<model_group>& group) const {
        const model_group* effective = effective_group(group);
        return effective != nullptr &&
               effective->compositor() == compositor_kind::all;
      }

      // The group of a content model.  The parser wraps a group reference
      // that is the whole content in a sequence with that one reference
      // (occurrence 1 to 1).  For this wrapper, the result is the group that
      // the reference names.  A missing group gives null.
      const model_group*
      effective_group(const std::optional<model_group>& group) const {
        if (!group.has_value()) {
          return nullptr;
        } else if (const group_ref* ref = sole_group_ref(*group)) {
          const model_group_def* def = index_.group(ref->ref);
          return def != nullptr ? &def->group() : &*group;
        } else {
          return &*group;
        }
      }

      static const group_ref*
      sole_group_ref(const model_group& group) {
        const auto& particles = group.particles();
        if (particles.size() == 1 && particles.front().occurs.min_occurs == 1 &&
            particles.front().occurs.max_occurs == 1) {
          return std::get_if<group_ref>(&particles.front().term);
        } else {
          return nullptr;
        }
      }

      // True when the content of `type` is one xs:all group: its own group
      // is xs:all and its base has no content or an all group, or it has no
      // group and its base has an all group.
      bool
      is_all_content(const complex_type& type) const {
        const auto* content =
            std::get_if<complex_content>(&type.content().detail);
        if (content != nullptr) {
          const complex_type* base = extended_base(type);
          const bool base_all = base != nullptr && is_all_content(*base);
          const bool base_none = base == nullptr || has_no_content(*base);
          return (is_all_group(content->content_model) &&
                  (base_all || base_none)) ||
                 (!has_particles(content->content_model) && base_all);
        } else {
          return false;
        }
      }

      // True when `type` has no element and no wildcard in its content.
      bool
      has_no_content(const complex_type& type) const {
        const auto* content =
            std::get_if<complex_content>(&type.content().detail);
        const complex_type* base = extended_base(type);
        return content == nullptr ||
               (!has_particles(content->content_model) &&
                (base == nullptr || has_no_content(*base)));
      }

      static bool
      has_particles(const std::optional<model_group>& group) {
        return group.has_value() && !group->particles().empty();
      }

      // The base of an extension with complex content, or null.
      const complex_type*
      extended_base(const complex_type& type) const {
        const auto* content =
            std::get_if<complex_content>(&type.content().detail);
        return content != nullptr &&
                       content->derivation == derivation_method::extension
                   ? index_.complex(content->base_type_name)
                   : nullptr;
      }

      // An extension combines its wildcard with the base type's. The
      // namespace of each wildcard belongs to its own schema document.
      content_model
      with_open_content(const complex_type& type, content_model model) {
        std::vector<content_model> choices;
        bool interleave = false;
        for (auto* t = &type; t; t = extended_base(*t)) {
          const schema* owner = index_.schema_of(t);
          const auto* open =
              t->open_content_value() ? &*t->open_content_value() : nullptr;
          if (!open && owner && owner->default_open_content() &&
              (t->content().kind != content_kind::empty ||
               owner->default_open_content_applies_to_empty())) {
            open = &*owner->default_open_content();
          }
          if (open && open->mode != open_content_mode::none) {
            interleave |= open->mode == open_content_mode::interleave;
            choices.push_back(
                wildcard_leaf(open->wc, index_.home_namespace(t)));
          }
        }
        if (choices.empty()) return model;
        auto extra =
            any_number_of(content_model::choice_of(std::move(choices)));
        return interleave ? content_model::interleave(std::move(model), extra)
                          : content_model::sequence(std::move(model), extra);
      }

      // A base type is a complex type, xs:anyType or a simple type.
      void
      require_base(const complex_type& type) {
        const qname base = base_name_of(type);
        if (!base.local_name().empty() && !is_any_type(base) &&
            index_.complex(base) == nullptr && index_.simple(base) == nullptr &&
            !is_builtin_simple_type(base)) {
          throw std::invalid_argument("The base type " + describe(base) +
                                      " is not defined.");
        }
      }

      type_rule
      complex_rule(const complex_type& type) {
        require_base(type);
        type_rule rule;
        rule.is_abstract = type.abstract();
        if (has_simple_content(type)) {
          rule.value = checkers_.value_of(type);
        } else {
          rule.children_allowed = true;
          rule.text_allowed =
              type.mixed() || type.content().kind == content_kind::mixed;
          auto model = content_of(type);
          rule.model = with_open_content(type, std::move(model));
        }
        for (auto* t = &type; t; t = index_.complex(base_name_of(*t))) {
          for (const auto& a : t->assertions())
            rule.assertions.push_back(
                compile_predicate(a.test, a.default_namespace));
        }
        rule.attributes = attributes_.compile(type);
        return rule;
      }

      type_rule
      any_type_rule() {
        type_rule rule;
        rule.text_allowed = true;
        rule.children_allowed = true;
        particle_entry entry;
        entry.is_wildcard = true;
        entry.process = process_contents::lax;
        rule.model = any_number_of(content_model::leaf(
            name_test::any_namespace(), add_particle(entry)));
        rule.attributes.wildcards.push_back(attribute_wildcard{
            {name_test::any_namespace()}, process_contents::lax});
        return rule;
      }

      type_rule
      simple_rule(const qname& name) {
        type_rule rule;
        rule.value = checkers_.value_of(name);
        return rule;
      }

      // Builds the rule of the type `name`, with its own list of leaves.
      type_rule
      build_type(const qname& name) {
        std::vector<std::size_t> leaves;
        const type_scope scope(leaves_, active_groups_, leaves);
        const complex_type* complex = index_.complex(name);
        type_rule rule;
        if (is_any_type(name)) {
          rule = any_type_rule();
        } else if (complex != nullptr) {
          rule = complex_rule(*complex);
        } else if (index_.simple(name) != nullptr ||
                   is_builtin_simple_type(name)) {
          rule = simple_rule(name);
        } else {
          throw std::invalid_argument("The type " + describe(name) +
                                      " is not defined.");
        }
        rule.leaves = std::move(leaves);
        rule.name = name;
        return rule;
      }

      // The index of the rule of the type `name`.  The index exists before
      // the rule is built, so that a recursive schema ends.
      std::size_t
      type_index(const qname& name) {
        const auto known = type_ids_.find(name);
        if (known != type_ids_.end()) {
          return known->second;
        } else {
          const std::size_t slot = out_.types.size();
          out_.types.emplace_back();
          type_ids_.emplace(name, slot);
          auto rule = build_type(name);
          out_.types[slot] = std::move(rule);
          return slot;
        }
      }

      const schema_set& schemas_;
      schema_index index_;
      type_checkers checkers_;
      attribute_compiler attributes_;
      type_derivation derivation_;
      grammar::impl out_;
      std::unordered_map<qname, std::size_t> type_ids_;
      std::vector<std::size_t>* leaves_ = nullptr;
      std::vector<qname> active_groups_;
      std::vector<const complex_type*> active_bases_;
    };

  } // namespace

  grammar::grammar(std::shared_ptr<const impl> compiled)
      : impl_(std::move(compiled)) {}

  grammar
  grammar::compile(const schema_set& schemas, const grammar_options& options) {
    return grammar(
        std::make_shared<const impl>(compiler(schemas, options).build()));
  }

} // namespace xb::validation
