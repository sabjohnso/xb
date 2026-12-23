#pragma once

#include <xb/schema.hpp>

#include <map>

namespace xb {

  // The resolved model uses the same table for references to named types
  // and inline components. A key starting with '#' cannot be an XML NCName.
  // It never participates in lookup by xsi:type or C++ name allocation.
  class component_index {
    schema& document_;
    const std::string prefix_;
    std::size_t next_ = 0;
    std::map<const void*, qname> indexed_;
    std::vector<simple_type> simple_;
    std::vector<complex_type> complex_;

    qname
    key() {
      return {document_.target_namespace(), prefix_ + std::to_string(next_++)};
    }

    // Particles are move-only. Project the immutable definition onto a
    // working graph, preserving the identities of nested declarations.
    static model_group
    copy_group(const model_group& group) {
      model_group result(group.compositor());
      for (const auto& p : group.particles())
        std::visit(
            [&](const auto& term) {
              if constexpr (std::is_same_v<std::decay_t<decltype(term)>,
                                           std::unique_ptr<model_group>>) {
                result.add_particle(
                    {term ? std::make_unique<model_group>(copy_group(*term))
                          : nullptr,
                     p.occurs});
              } else
                result.add_particle({term, p.occurs});
            },
            p.term);
      return result;
    }

    static complex_type
    copy_type(const complex_type& t) {
      content_type content;
      content.kind = t.content_.kind;
      if (const auto* sc = std::get_if<simple_content>(&t.content_.detail))
        content.detail = *sc;
      else if (const auto* cc =
                   std::get_if<complex_content>(&t.content_.detail)) {
        complex_content copy{cc->base_type_name, cc->derivation};
        if (cc->content_model)
          copy.content_model = copy_group(*cc->content_model);
        content.detail = std::move(copy);
      }
      complex_type copy{{},
                        t.abstract_,
                        t.mixed_,
                        std::move(content),
                        t.attributes_,
                        t.attribute_group_refs_,
                        t.attribute_wildcard_,
                        t.open_content_,
                        t.assertions_};
      copy.doc_annotation_ = t.doc_annotation_;
      copy.block_controls_ = t.block_controls_;
      copy.final_controls_ = t.final_controls_;
      return copy;
    }

    void
    children(simple_type& parent, const std::string& hint) {
      std::size_t i = 0;
      for (const auto& type : parent.inline_types_) {
        switch (parent.variety_) {
          case simple_type_variety::atomic:
            parent.base_type_name_ = index_simple(type, hint + "_base");
            break;
          case simple_type_variety::list:
            parent.item_type_name_ = index_simple(type, hint + "_item");
            break;
          case simple_type_variety::union_type:
            parent.member_type_names_.push_back(
                index_simple(type, hint + "_member_" + std::to_string(i++)));
            break;
        }
      }
    }

    qname
    index_simple(simple_type t, const std::string& hint) {
      t.set_name(key());
      t.declaration_hint_ = hint;
      children(t, hint);
      simple_.push_back(std::move(t));
      return simple_.back().name();
    }

    void
    bind(qname& reference, const inline_type& type, const std::string& hint) {
      const auto* simple = type.simple();
      const auto* complex = type.complex();
      const void* id = simple ? static_cast<const void*>(simple) : complex;
      if (!id) return;
      auto [it, first] = indexed_.try_emplace(id);
      if (first) {
        if (simple)
          it->second = index_simple(*simple, hint);
        else {
          auto copy = copy_type(*complex);
          it->second = key();
          copy.set_name(it->second);
          copy.mark_anonymous();
          copy.declaration_hint_ = hint;
          visit(copy);
          complex_.push_back(std::move(copy));
        }
      }
      reference = it->second;
    }

    void
    visit(element_decl& element) {
      const auto& name = element.name().local_name();
      bind(element.type_name_, element.definition_, name + "_type");
      std::size_t i = 0;
      for (auto& alt : element.type_alternatives_)
        bind(alt.type_name, alt.definition,
             name + "_alt_" + std::to_string(i++));
    }

    void
    visit(model_group& group) {
      for (auto& p : group.particles_) {
        if (auto* element = std::get_if<element_decl>(&p.term))
          visit(*element);
        else if (auto* nested =
                     std::get_if<std::unique_ptr<model_group>>(&p.term);
                 nested && *nested)
          visit(**nested);
      }
    }

    void
    attributes(std::vector<attribute_use>& attrs) {
      for (auto& attr : attrs)
        bind(attr.type_name, attr.definition, attr.name.local_name() + "_type");
    }

    void
    visit(complex_type& t) {
      if (auto* cc = std::get_if<complex_content>(&t.content_.detail);
          cc && cc->content_model)
        visit(*cc->content_model);
      attributes(t.attributes_);
    }

  public:
    component_index(schema& document, std::size_t position)
        : document_(document), prefix_("#" + std::to_string(position) + ".") {}

    void
    build() {
      // A schema extracted with take_schemas() may be added to another set.
      std::erase_if(document_.simple_types_,
                    [](const auto& t) { return t.anonymous(); });
      std::erase_if(document_.complex_types_,
                    [](const auto& t) { return t.anonymous(); });
      for (auto& t : document_.simple_types_)
        std::erase_if(t.member_type_names_, [](const auto& m) {
          return m.local_name().starts_with('#');
        });
      for (auto& t : document_.simple_types_)
        children(t, t.name().local_name());
      for (auto& t : document_.complex_types_)
        visit(t);
      for (auto& e : document_.elements_)
        visit(e);
      for (auto& a : document_.attributes_)
        bind(a.type_name_, a.definition_, a.name().local_name() + "_type");
      for (auto& g : document_.model_group_defs_)
        visit(g.group_);
      for (auto& g : document_.attribute_group_defs_)
        attributes(g.attributes_);
      for (auto& t : simple_)
        document_.add_simple_type(std::move(t));
      for (auto& t : complex_)
        document_.add_complex_type(std::move(t));
    }
  };
} // namespace xb
