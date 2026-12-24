#include "dtd_rules.hpp"
#include "xml_names.hpp"
#include <algorithm>
#include <utility>
#include <xb/dtd_translator.hpp>
#include <xb/namespace_uri.hpp>

#include <unordered_map>
#include <unordered_set>

namespace xb {

  namespace {

    using at = dtd::attribute_type;

    using dtd::xml_name;

    bool
    lexical(at type, std::string_view value,
            const std::unordered_set<std::string>* unparsed = nullptr) {
      if (type == at::cdata) return true;
      const bool list =
          type == at::idrefs || type == at::entities || type == at::nmtokens;
      const bool token = type == at::nmtoken || type == at::nmtokens ||
                         type == at::enumeration;
      // XML 1.0 [6]-[8] use a literal space between normalized tokens.
      for (;;) {
        auto end = list ? value.find(' ') : value.npos;
        auto word = value.substr(0, end);
        if (!(token ? is_xml_nmtoken(word) : is_xml_name(word))) return false;
        if (unparsed && (type == at::entity || type == at::entities) &&
            !unparsed->contains(std::string(word)))
          return false;
        if (end == value.npos) return true;
        value.remove_prefix(end + 1);
      }
    }

    void
    unique(const std::vector<std::string>& names, const std::string& where) {
      std::unordered_set<std::string_view> seen;
      for (const auto& name : names)
        if (!seen.insert(name).second)
          throw dtd_validity_error("Duplicate " + name + " in " + where);
    }

    // XML 1.0 §§3.3.1-2. A default must be syntactically legal even
    // when overridden. Entity membership is checked only on actual use.
    void
    check_default(const dtd::attribute_def& a) {
      if (a.dflt == dtd::default_kind::value ||
          a.dflt == dtd::default_kind::fixed) {
        if (a.type == at::id || !lexical(a.type, a.default_value) ||
            (!a.enum_values.empty() &&
             std::ranges::find(a.enum_values, a.default_value) ==
                 a.enum_values.end()))
          throw dtd_validity_error("Invalid default for " + a.name);
      }
    }

    struct attribute_constraints {
      bool id = false, notation = false;
      std::unordered_set<std::string> seen;

      void
      check(const dtd::attribute_def& a, bool empty,
            const std::unordered_set<std::string>& notations) {
        unique(a.enum_values, a.name);
        check_default(a);
        if (a.name == "xml:space" &&
            (a.type != at::enumeration ||
             std::ranges::any_of(a.enum_values, [](auto& token) {
               return token != "preserve" && token != "default";
             })))
          throw dtd_validity_error("Invalid xml:space declaration");
        if (a.type == at::id && std::exchange(id, true))
          throw dtd_validity_error("Multiple ID attributes");
        if (a.type == at::notation) {
          if (empty || std::exchange(notation, true))
            throw dtd_validity_error("Invalid NOTATION attribute " + a.name);
          for (auto& value : a.enum_values)
            if (!notations.contains(value))
              throw dtd_validity_error("Undeclared notation " + value);
        }
      }
    };

    struct translator {
      schema result;
      const dtd::document& doc;
      std::unordered_set<std::string> translated_types;

      // Merged attributes: element_name -> vector of attribute_def
      std::unordered_map<std::string, std::vector<const dtd::attribute_def*>>
          attr_map;

      // Element index: name -> element_decl
      std::unordered_map<std::string, const dtd::element_decl*> elem_map;

      std::shared_ptr<dtd::rules> rules = std::make_shared<dtd::rules>();
      std::size_t next_enum = 0;

      explicit translator(const dtd::document& d) : doc(d) {
        unique(doc.notations, "NOTATION declarations");
        std::unordered_set<std::string> notations(doc.notations.begin(),
                                                  doc.notations.end());
        for (auto& e : doc.entities) {
          if (!e.is_parameter && e.value.starts_with("&#"))
            rules->references.insert("&" + e.name + ";");
          if (!e.notation.empty()) {
            if (!notations.contains(e.notation))
              throw dtd_validity_error("Undeclared notation " + e.notation);
            rules->unparsed.insert(e.name);
          }
        }
        for (auto& ed : doc.elements) {
          if (!elem_map.emplace(ed.name, &ed).second)
            throw dtd_validity_error("Duplicate element " + ed.name);
          unique(ed.content.mixed_names, ed.name);
          rules->kinds.emplace(xml_name(ed.name), ed.content.kind);
        }
        std::unordered_map<std::string, attribute_constraints> constraints;
        for (auto& al : doc.attlists) {
          auto& state = constraints[al.element_name];
          auto owner = xml_name(al.element_name);
          for (auto& a : al.attributes) {
            // XML 1.0 §3.3: the first binding of an attribute wins.
            if (state.seen.insert(a.name).second) {
              state.check(a, rules->empty(owner), notations);
              attr_map[al.element_name].push_back(&a);
              rules->attributes[owner].emplace(xml_name(a.name), a.type);
            }
          }
        }
        result.set_dtd_rules(rules);
      }

      // Map DTD attribute type to XSD type qname
      qname
      attr_type_qname(const dtd::attribute_def& ad) {
        switch (ad.type) {
          case dtd::attribute_type::cdata:
            return qname(namespace_uri::xsd, "string");
          case dtd::attribute_type::id:
            return qname(namespace_uri::xsd, "ID");
          case dtd::attribute_type::idref:
            return qname(namespace_uri::xsd, "IDREF");
          case dtd::attribute_type::idrefs:
            return qname(namespace_uri::xsd, "IDREFS");
          case dtd::attribute_type::nmtoken:
            return qname(namespace_uri::xsd, "NMTOKEN");
          case dtd::attribute_type::nmtokens:
            return qname(namespace_uri::xsd, "NMTOKENS");
          case dtd::attribute_type::entity:
            return qname(namespace_uri::xsd, "ENTITY");
          case dtd::attribute_type::entities:
            return qname(namespace_uri::xsd, "ENTITIES");
          case dtd::attribute_type::notation:
          case dtd::attribute_type::enumeration: {
            // Create a simple type with enumeration facets
            std::string type_name =
                "DtdEnumeration" + std::to_string(++next_enum);
            qname tn("", type_name);
            facet_set facets;
            facets.enumeration = ad.enum_values;
            result.add_simple_type(simple_type(
                tn, simple_type_variety::atomic,
                qname(namespace_uri::xsd, "string"), std::move(facets)));
            return tn;
          }
        }
        return qname(namespace_uri::xsd, "string");
      }

      // Build attribute_use list for an element
      std::vector<attribute_use>
      build_attributes(const std::string& element_name) {
        std::vector<attribute_use> attrs;
        auto it = attr_map.find(element_name);
        if (it == attr_map.end()) return attrs;

        for (const auto* ad : it->second) {
          attribute_use au;
          au.name = xml_name(ad->name);
          au.type_name = attr_type_qname(*ad);
          au.required = (ad->dflt == dtd::default_kind::required);

          if (ad->dflt == dtd::default_kind::fixed) {
            au.fixed_value = ad->default_value;
          } else if (ad->dflt == dtd::default_kind::value) {
            au.default_value = ad->default_value;
          }

          attrs.push_back(std::move(au));
        }
        return attrs;
      }

      // Map quantifier to occurrence
      occurrence
      quantifier_occurrence(dtd::quantifier q) {
        switch (q) {
          case dtd::quantifier::one:
            return {1, 1};
          case dtd::quantifier::optional:
            return {0, 1};
          case dtd::quantifier::zero_or_more:
            return {0, unbounded};
          case dtd::quantifier::one_or_more:
            return {1, unbounded};
        }
        return {1, 1};
      }

      // Resolve the type for a child element by name
      qname
      resolve_child_type(const std::string& name) {
        auto it = elem_map.find(name);
        if (it != elem_map.end()) {
          // Ensure the referenced element is translated
          translate_element(*it->second);
          // Pure text elements map to xs:string directly
          if (it->second->content.kind == dtd::content_kind::mixed &&
              it->second->content.mixed_names.empty() &&
              attr_map.find(name) == attr_map.end()) {
            return qname(namespace_uri::xsd, "string");
          }
          return qname("", name + "Type");
        }
        // Unknown child element — default to xs:string
        return qname(namespace_uri::xsd, "string");
      }

      // Translate a content particle into schema particles
      void
      translate_particle(const dtd::content_particle& cp,
                         std::vector<particle>& particles) {
        if (cp.kind == dtd::particle_kind::name) {
          auto elem_name = xml_name(cp.name);
          qname type_name = resolve_child_type(cp.name);
          particles.emplace_back(element_decl(elem_name, type_name),
                                 quantifier_occurrence(cp.quant));
        } else if (cp.kind == dtd::particle_kind::sequence ||
                   cp.kind == dtd::particle_kind::choice) {
          compositor_kind comp = (cp.kind == dtd::particle_kind::sequence)
                                     ? compositor_kind::sequence
                                     : compositor_kind::choice;

          std::vector<particle> inner;
          for (const auto& child : cp.children) {
            translate_particle(child, inner);
          }

          auto mg = std::make_unique<model_group>(comp, std::move(inner));
          particles.emplace_back(std::move(mg),
                                 quantifier_occurrence(cp.quant));
        }
      }

      void
      translate_element(const dtd::element_decl& ed) {
        std::string type_name_str = ed.name + "Type";
        auto elem_name = xml_name(ed.name);
        qname type_name("", type_name_str);

        if (translated_types.count(ed.name)) return;
        translated_types.insert(ed.name);

        auto attrs = build_attributes(ed.name);

        switch (ed.content.kind) {
          case dtd::content_kind::empty: {
            content_type ct;
            result.add_complex_type(complex_type(
                type_name, false, false, std::move(ct), std::move(attrs)));
            result.add_element(element_decl(elem_name, type_name));
            break;
          }

          case dtd::content_kind::any: {
            model_group model(compositor_kind::sequence);
            model.add_particle(particle(wildcard{}, occurrence{0, unbounded}));
            complex_content cc(qname{}, derivation_method::restriction,
                               std::move(model));
            content_type ct(content_kind::mixed, std::move(cc));
            result.add_complex_type(complex_type(
                type_name, false, true, std::move(ct), std::move(attrs)));
            result.add_element(element_decl(elem_name, type_name));
            break;
          }

          case dtd::content_kind::mixed: {
            if (ed.content.mixed_names.empty() && attrs.empty()) {
              // Pure text: (#PCDATA) -> use xs:string directly
              result.add_element(
                  element_decl(elem_name, qname(namespace_uri::xsd, "string")));
            } else if (ed.content.mixed_names.empty()) {
              // Text with attributes
              content_type ct;
              result.add_complex_type(complex_type(
                  type_name, false, true, std::move(ct), std::move(attrs)));
              result.add_element(element_decl(elem_name, type_name));
            } else {
              // Mixed content with child elements
              std::vector<particle> particles;
              for (const auto& name : ed.content.mixed_names) {
                auto child_name = xml_name(name);
                qname child_type = resolve_child_type(name);
                particles.emplace_back(element_decl(child_name, child_type));
              }
              model_group mg(compositor_kind::sequence);
              mg.add_particle(
                  particle(std::make_unique<model_group>(
                               compositor_kind::choice, std::move(particles)),
                           occurrence{0, unbounded}));
              complex_content cc(qname{}, derivation_method::restriction,
                                 std::move(mg));
              content_type ct(content_kind::mixed, std::move(cc));
              result.add_complex_type(complex_type(
                  type_name, false, true, std::move(ct), std::move(attrs)));
              result.add_element(element_decl(elem_name, type_name));
            }
            break;
          }

          case dtd::content_kind::children: {
            if (!ed.content.particle.has_value()) {
              content_type ct;
              result.add_complex_type(complex_type(
                  type_name, false, false, std::move(ct), std::move(attrs)));
              result.add_element(element_decl(elem_name, type_name));
              break;
            }

            auto& root_cp = *ed.content.particle;
            compositor_kind comp = (root_cp.kind == dtd::particle_kind::choice)
                                       ? compositor_kind::choice
                                       : compositor_kind::sequence;

            std::vector<particle> particles;
            if (root_cp.quant != dtd::quantifier::one ||
                root_cp.kind == dtd::particle_kind::name) {
              comp = compositor_kind::sequence;
              translate_particle(root_cp, particles);
            } else
              for (const auto& child : root_cp.children) {
                translate_particle(child, particles);
              }

            model_group mg(comp, std::move(particles));
            complex_content cc(qname{}, derivation_method::restriction,
                               std::move(mg));
            content_type ct(content_kind::element_only, std::move(cc));
            result.add_complex_type(complex_type(
                type_name, false, false, std::move(ct), std::move(attrs)));
            result.add_element(element_decl(elem_name, type_name));
            break;
          }
        }
      }

      void
      translate() {
        // Target namespace is always empty for DTDs
        result.set_target_namespace("");

        for (const auto& ed : doc.elements) {
          translate_element(ed);
        }
      }
    };

  } // namespace

  bool
  dtd::rules::accepts(const qname& element, const qname& attribute,
                      std::string_view value) const {
    auto owner = attributes.find(element);
    if (owner == attributes.end()) return true;
    auto found = owner->second.find(attribute);
    return found == owner->second.end() ||
           lexical(found->second, value, &unparsed);
  }

  schema_set
  dtd_translate(const dtd::document& doc) {
    translator tr(doc);
    tr.translate();

    schema_set ss;
    ss.add(std::move(tr.result));
    ss.resolve();
    return ss;
  }

} // namespace xb
