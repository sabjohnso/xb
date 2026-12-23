// GCC emits a false -Wmaybe-uninitialized when particle values (whose
// variant includes std::unique_ptr<model_group>) are emplace_back'd into
// a vector at -O3. The analyzer traces destruction through the inactive
// unique_ptr arm. Suppress here; matched by the pop at EOF.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include <xb/namespace_uri.hpp>
#include <xb/rng_translator.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace xb {

  namespace {

    struct translator {
      schema result;
      std::unordered_map<std::string, const rng::define*> define_map;
      // A local type may be visited before its global root declaration.
      std::unordered_set<qname> translated_types;

      void
      build_define_map(const rng::grammar_pattern& g) {
        for (const auto& d : g.defines) {
          define_map[d.name] = &d;
        }
      }

      // Follow aliases, stopping at the first non-reference pattern.
      const rng::pattern&
      dereference(const rng::pattern& input) const {
        auto p = &input;
        for (std::size_t i = 0; p->holds<rng::ref_pattern>(); ++i) {
          auto& name = p->get<rng::ref_pattern>().name;
          auto it = define_map.find(name);
          if (it == define_map.end() || !it->second->body ||
              i >= define_map.size())
            throw std::runtime_error("rng_translate: invalid reference " +
                                     name);
          p = it->second->body.get();
        }
        return *p;
      }

      // Map a RELAX NG data type to an XSD qname
      qname
      data_type_qname(const rng::data_pattern& dp) {
        if (dp.datatype_library == namespace_uri::xsd_datatypes ||
            dp.datatype_library == namespace_uri::xsd) {
          return qname(namespace_uri::xsd, dp.type);
        }
        // Built-in RELAX NG types
        if (dp.datatype_library.empty()) {
          if (dp.type == "string") return qname(namespace_uri::xsd, "string");
          if (dp.type == "token") return qname(namespace_uri::xsd, "token");
        }
        throw std::runtime_error("rng_translate: unsupported datatype " +
                                 dp.type);
      }

      // Determine the XSD type for a content pattern
      // Returns the type qname, or empty qname if it needs a complex type
      qname
      content_type_name(const rng::pattern& input) {
        auto& p = dereference(input);
        if (p.holds<rng::text_pattern>()) {
          return qname(namespace_uri::xsd, "string");
        }
        if (p.holds<rng::data_pattern>()) {
          return data_type_qname(p.get<rng::data_pattern>());
        }
        return qname(); // needs inline complex type
      }

      // Helper to make inner particles optional (min=0)
      void
      make_optional(std::vector<particle>& inner_particles,
                    std::vector<attribute_use>& inner_attrs,
                    std::vector<particle>& particles,
                    std::vector<attribute_use>& attrs) {
        for (auto& ip : inner_particles) {
          if (ip.occurs.is_unbounded()) {
            ip.occurs.min_occurs = 0;
          } else {
            ip.occurs = occurrence{0, ip.occurs.max_occurs};
          }
          particles.push_back(std::move(ip));
        }
        for (auto& ia : inner_attrs) {
          ia.required = false;
          attrs.push_back(std::move(ia));
        }
      }

      // Translate a content pattern into particles for a model_group.
      // Sets found_text=true if a text_pattern is encountered (indicates
      // mixed content when it appears alongside element particles).
      void
      translate_content_particles(const rng::pattern& p,
                                  std::vector<particle>& particles,
                                  std::vector<attribute_use>& attrs,
                                  bool& found_text) {
        if (p.holds<rng::element_pattern>()) {
          auto& elem = p.get<rng::element_pattern>();
          if (elem.name.holds<rng::specific_name>()) {
            auto& sn = elem.name.get<rng::specific_name>();
            qname elem_name(sn.ns, sn.local_name);
            particles.emplace_back(declaration(elem, elem_name));
          }
        } else if (p.holds<rng::attribute_pattern>()) {
          auto& attr = p.get<rng::attribute_pattern>();
          if (attr.name.holds<rng::specific_name>()) {
            auto& sn = attr.name.get<rng::specific_name>();
            qname attr_name(sn.ns, sn.local_name);
            qname type_name(namespace_uri::xsd, "string");
            if (attr.content) {
              auto tn = content_type_name(*attr.content);
              if (tn != qname()) type_name = tn;
            }
            attrs.push_back(attribute_use{attr_name, type_name, true,
                                          std::nullopt, std::nullopt});
          }
        } else if (p.holds<rng::text_pattern>()) {
          found_text = true;
        } else if (p.holds<rng::group_pattern>()) {
          auto& g = p.get<rng::group_pattern>();
          if (g.left)
            translate_content_particles(*g.left, particles, attrs, found_text);
          if (g.right)
            translate_content_particles(*g.right, particles, attrs, found_text);
        } else if (p.holds<rng::interleave_pattern>()) {
          auto& il = p.get<rng::interleave_pattern>();
          if (il.left)
            translate_content_particles(*il.left, particles, attrs, found_text);
          if (il.right)
            translate_content_particles(*il.right, particles, attrs,
                                        found_text);
        } else if (p.holds<rng::one_or_more_pattern>()) {
          auto& om = p.get<rng::one_or_more_pattern>();
          if (om.content) {
            std::vector<particle> inner;
            std::vector<attribute_use> inner_attrs;
            translate_content_particles(*om.content, inner, inner_attrs,
                                        found_text);
            for (auto& ip : inner) {
              ip.occurs = occurrence{1, unbounded};
              particles.push_back(std::move(ip));
            }
            for (auto& ia : inner_attrs)
              attrs.push_back(std::move(ia));
          }
        } else if (p.holds<rng::choice_pattern>()) {
          auto& ch = p.get<rng::choice_pattern>();
          if (ch.right && ch.right->holds<rng::empty_pattern>() && ch.left) {
            std::vector<particle> inner;
            std::vector<attribute_use> inner_attrs;
            translate_content_particles(*ch.left, inner, inner_attrs,
                                        found_text);
            make_optional(inner, inner_attrs, particles, attrs);
          } else if (ch.left && ch.left->holds<rng::empty_pattern>() &&
                     ch.right) {
            std::vector<particle> inner;
            std::vector<attribute_use> inner_attrs;
            translate_content_particles(*ch.right, inner, inner_attrs,
                                        found_text);
            make_optional(inner, inner_attrs, particles, attrs);
          } else {
            if (ch.left)
              translate_content_particles(*ch.left, particles, attrs,
                                          found_text);
            if (ch.right)
              translate_content_particles(*ch.right, particles, attrs,
                                          found_text);
          }
        } else if (p.holds<rng::ref_pattern>()) {
          auto& ref = p.get<rng::ref_pattern>();
          auto it = define_map.find(ref.name);
          if (it != define_map.end() && it->second->body)
            translate_content_particles(*it->second->body, particles, attrs,
                                        found_text);
        }
        // empty, data, value: no particles in complex content
      }

      // Determine compositor kind from a pattern
      compositor_kind
      pattern_compositor(const rng::pattern& p) {
        if (p.holds<rng::interleave_pattern>())
          return compositor_kind::interleave;
        if (p.holds<rng::choice_pattern>()) {
          // Check if this is a true choice (not optional/zeroOrMore)
          auto& ch = p.get<rng::choice_pattern>();
          if ((ch.right && ch.right->holds<rng::empty_pattern>()) ||
              (ch.left && ch.left->holds<rng::empty_pattern>())) {
            return compositor_kind::sequence; // optional, treat as sequence
          }
          return compositor_kind::choice;
        }
        return compositor_kind::sequence;
      }

      // Flattening can hide choices and interleaves under a group. Counts
      // add only when every particle is a required member of a sequence.
      bool
      required_sequence(const rng::pattern& input) const {
        const auto& p = dereference(input);
        if (p.holds<rng::group_pattern>()) {
          auto& g = p.get<rng::group_pattern>();
          return required_sequence(*g.left) && required_sequence(*g.right);
        }
        return p.holds<rng::element_pattern>() ||
               p.holds<rng::attribute_pattern>();
      }

      // Deduplicate particles by element qname, keeping the most permissive
      // occurrence (min of min_occurs, max of max_occurs). RELAX NG interleave
      // flattening can produce the same element multiple times.
      void
      deduplicate_particles(std::vector<particle>& particles, bool sequence) {
        std::unordered_map<std::string, std::size_t> seen;
        std::vector<particle> result;
        for (auto& p : particles) {
          auto* ed = std::get_if<element_decl>(&p.term);
          if (!ed) {
            result.push_back(std::move(p));
            continue;
          }
          std::string key =
              ed->name().namespace_uri() + "#" + ed->name().local_name();
          auto it = seen.find(key);
          if (it == seen.end()) {
            seen[key] = result.size();
            result.push_back(std::move(p));
          } else {
            auto& existing = result[it->second];
            // Adjacent, required particles in a sequence add their counts.
            // A repeated name in a flattened alternative is a different case.
            if (sequence && it->second + 1 == result.size() &&
                existing.occurs.min_occurs == existing.occurs.max_occurs &&
                p.occurs == occurrence{} &&
                std::get<element_decl>(existing.term).type_name() ==
                    ed->type_name()) {
              ++existing.occurs.min_occurs;
              ++existing.occurs.max_occurs;
              continue;
            }
            existing.occurs.min_occurs =
                std::min(existing.occurs.min_occurs, p.occurs.min_occurs);
            existing.occurs.max_occurs = unbounded;
          }
        }
        particles = std::move(result);
      }

      // Deduplicate attributes by qname. RELAX NG interleave flattening can
      // produce the same attribute multiple times from different branches.
      void
      deduplicate_attributes(std::vector<attribute_use>& attrs) {
        std::unordered_map<std::string, std::size_t> seen;
        std::vector<attribute_use> result;
        for (auto& a : attrs) {
          std::string key = a.name.namespace_uri() + "#" + a.name.local_name();
          if (seen.find(key) == seen.end()) {
            seen[key] = result.size();
            result.push_back(std::move(a));
          }
          // Duplicates are silently dropped (first-wins)
        }
        attrs = std::move(result);
      }

      // Translate an element body into a complex type
      void
      translate_element_body(const qname& elem_name, const rng::pattern& body) {
        if (!translated_types.insert(elem_name).second) return;

        std::vector<particle> particles;
        std::vector<attribute_use> attrs;
        bool is_mixed = false;
        translate_content_particles(body, particles, attrs, is_mixed);
        compositor_kind compositor = pattern_compositor(dereference(body));
        deduplicate_particles(particles, required_sequence(body));
        deduplicate_attributes(attrs);

        if (particles.empty() && attrs.empty()) {
          // Empty content type (text-only mixed becomes empty content)
          content_type ct;
          result.add_complex_type(
              complex_type(elem_name, false, is_mixed, std::move(ct)));
          return;
        }

        if (particles.empty()) {
          // Attributes only → empty content with attributes
          content_type ct;
          result.add_complex_type(complex_type(
              elem_name, false, is_mixed, std::move(ct), std::move(attrs)));
          return;
        }

        // Build model group
        model_group mg(compositor, std::move(particles));
        complex_content cc(qname{}, derivation_method::restriction,
                           std::move(mg));
        content_kind ck =
            is_mixed ? content_kind::mixed : content_kind::element_only;
        content_type ct(ck, std::move(cc));
        result.add_complex_type(complex_type(elem_name, false, is_mixed,
                                             std::move(ct), std::move(attrs)));
      }

      element_decl
      declaration(const rng::element_pattern& elem, const qname& name) {
        auto type = elem.content ? content_type_name(*elem.content)
                                 : qname(namespace_uri::xsd, "string");
        if (type == qname()) {
          type = name;
          translate_element_body(name, *elem.content);
        }
        return element_decl(name, type);
      }

      std::unordered_set<const rng::pattern*> visited;
      std::unordered_set<qname> roots;

      void
      translate_roots(const rng::pattern& input) {
        const auto& p = dereference(input);
        if (!visited.insert(&p).second) return;
        if (p.holds<rng::choice_pattern>()) {
          auto& choice = p.get<rng::choice_pattern>();
          translate_roots(*choice.left);
          translate_roots(*choice.right);
        } else if (p.holds<rng::element_pattern>()) {
          const auto& elem = p.get<rng::element_pattern>();
          declare_names(elem, elem.name);
        }
      }

      void
      declare_names(const rng::element_pattern& elem,
                    const rng::name_class& nc) {
        if (nc.holds<rng::specific_name>()) {
          auto& sn = nc.get<rng::specific_name>();
          qname name(sn.ns, sn.local_name);
          if (roots.insert(name).second) {
            if (roots.size() == 1) result.set_target_namespace(sn.ns);
            result.add_element(declaration(elem, name));
          }
        } else if (nc.holds<rng::choice_name_class>()) {
          auto& choice = nc.get<rng::choice_name_class>();
          declare_names(elem, *choice.left);
          declare_names(elem, *choice.right);
        } else
          throw std::runtime_error(
              "rng_translate: wildcard document root is unsupported");
      }

      void
      translate_grammar(const rng::grammar_pattern& g) {
        build_define_map(g);
        if (g.start) translate_roots(*g.start);
      }
    };

  } // namespace

  schema_set
  rng_translate(const rng::pattern& simplified) {
    if (!simplified.holds<rng::grammar_pattern>()) {
      throw std::runtime_error(
          "rng_translate: expected a grammar pattern (run simplification "
          "first)");
    }

    translator tr;
    tr.translate_grammar(simplified.get<rng::grammar_pattern>());

    schema_set ss;
    ss.add(std::move(tr.result));
    ss.resolve();
    return ss;
  }

} // namespace xb

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
