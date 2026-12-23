#include <xb/doc_generator.hpp>
#include <xb/namespace_uri.hpp>

#include <xb/complex_type.hpp>
#include <xb/simple_type.hpp>

#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <xb/validation/simple_type_checker.hpp>

namespace xb {

  namespace {

    std::string
    default_value_for_builtin(const std::string& local_name) {
      if (local_name == "string" || local_name == "normalizedString" ||
          local_name == "token" || local_name == "Name" ||
          local_name == "NCName" || local_name == "NMTOKEN" ||
          local_name == "QName")
        return "string";
      if (local_name == "boolean") return "true";
      if (local_name == "int" || local_name == "integer" ||
          local_name == "long" || local_name == "short" ||
          local_name == "byte" || local_name == "unsignedInt" ||
          local_name == "unsignedLong" || local_name == "unsignedShort" ||
          local_name == "unsignedByte" || local_name == "nonNegativeInteger" ||
          local_name == "nonPositiveInteger")
        return "0";
      if (local_name == "positiveInteger") return "1";
      if (local_name == "negativeInteger") return "-1";
      if (local_name == "decimal" || local_name == "float" ||
          local_name == "double")
        return "0.0";
      if (local_name == "dateTimeStamp") return "2000-01-01T00:00:00Z";
      if (local_name == "yearMonthDuration") return "P0M";
      if (local_name == "dayTimeDuration") return "PT0S";
      if (local_name == "date") return "2000-01-01";
      if (local_name == "dateTime") return "2000-01-01T00:00:00";
      if (local_name == "time") return "00:00:00";
      if (local_name == "duration") return "PT0S";
      if (local_name == "base64Binary" || local_name == "hexBinary") return "";
      if (local_name == "anyURI") return "http://example.com";
      if (local_name == "language") return "en";
      if (local_name == "ID") return "id1";
      if (local_name == "IDREF") return "id1";
      if (local_name == "gYear") return "2000";
      if (local_name == "gYearMonth") return "2000-01";
      if (local_name == "gMonth") return "--01";
      if (local_name == "gMonthDay") return "--01-01";
      if (local_name == "gDay") return "---01";
      if (local_name == "anySimpleType" || local_name == "anyType")
        return "string";
      return "0";
    }

    bool
    is_xsd_builtin(const qname& type_name) {
      return validation::is_builtin_simple_type(type_name) ||
             type_name == qname{namespace_uri::xsd, "anyType"};
    }

    struct sample_value_plan {
      std::string text;
      bool allocate_id = false;

      // A repeated particle shares one plan. Assign an ID only when that
      // occurrence is emitted, after backtracking has finished.
      std::string
      render(std::size_t& next_id) const {
        return allocate_id ? "id" + std::to_string(next_id++) : text;
      }
    };

    // Preserve repetition counts without expanding large minOccurs in memory.
    // A group contributes children, but has no element of its own.
    struct sample {
      const element_decl* element = nullptr;
      std::size_t count = 1;
      std::vector<std::pair<qname, sample_value_plan>> attributes;
      std::optional<sample_value_plan> text;
      std::vector<sample> children;

      void
      write(xml_writer& writer, std::size_t& next_id) const {
        for (std::size_t i = 0; i < count; ++i) {
          if (element) {
            writer.start_element(element->name());
            for (const auto& [name, value] : attributes)
              writer.attribute(name, value.render(next_id));
            if (text) writer.characters(text->render(next_id));
          }
          for (const auto& child : children)
            child.write(writer, next_id);
          if (element) writer.end_element();
        }
      }
    };

    class generator_impl {
      const schema_set& schemas_;
      doc_generator_options options_;
      std::set<const complex_type*> active_;
      std::set<const model_group*> groups_;

    public:
      generator_impl(const schema_set& schemas, doc_generator_options options)
          : schemas_(schemas), options_(options) {}

      void
      generate(const qname& element_name, xml_writer& writer) {
        const auto* elem = schemas_.find_element(element_name);
        if (!elem)
          throw std::runtime_error("element not found: " +
                                   element_name.local_name());
        std::size_t next_id = 1;
        if (auto plan = plan_element(*elem))
          plan->write(writer, next_id);
        else
          throw std::runtime_error(
              "cannot generate " + element_name.local_name() +
              ": required content is recursive or exceeds max_depth");
      }

    private:
      std::optional<sample>
      plan_element(const element_decl& elem) {
        if (elem.abstract()) {
          for (const auto& schema : schemas_.schemas())
            for (const auto& member : schema.elements())
              if (member.substitution_group() == elem.name() &&
                  !member.abstract())
                if (auto plan = plan_element(member)) return plan;
          return std::nullopt;
        }
        sample result;
        result.element = &elem;
        if (auto& value =
                elem.fixed_value() ? elem.fixed_value() : elem.default_value())
          result.text = sample_value_plan{*value};
        const auto& name = elem.type_name();
        if (is_xsd_builtin(name)) {
          if (!result.text) result.text = default_value_for_type(name);
        } else if (const auto* type = schemas_.find_complex_type(name)) {
          // Revisiting a type cannot make a previously unavailable terminating
          // branch fit. Backtrack to the nearest optional particle or choice.
          if (active_.size() >= options_.max_depth ||
              !active_.insert(type).second)
            return std::nullopt;
          const bool fits = plan_type(*type, result);
          active_.erase(type);
          if (!fits) return std::nullopt;
        } else if (!result.text && schemas_.find_simple_type(name)) {
          result.text = default_value_for_type(name);
        }
        return result;
      }

      // XSD 1.1 Part 1 section 3.4.2. The most derived use wins, including
      // a prohibition. Content of an extension follows its base content.
      bool
      plan_type(const complex_type& type, sample& result) {
        std::set<qname> mentioned;
        std::set<const complex_type*> bases;
        std::vector<const model_group*> content;
        bool inherit_content = true;
        auto* current = &type;
        while (current) {
          if (!bases.insert(current).second)
            throw std::runtime_error("cyclic base type: " +
                                     current->name().local_name());
          add_attributes(*current, mentioned, result);
          const auto& detail = current->content().detail;
          if (const auto* simple = std::get_if<simple_content>(&detail)) {
            current = schemas_.find_complex_type(simple->base_type_name);
            if (!current && !result.text)
              result.text = default_value_for_type(simple->base_type_name);
          } else if (const auto* complex =
                         std::get_if<complex_content>(&detail)) {
            if (inherit_content && complex->content_model)
              content.push_back(&*complex->content_model);
            inherit_content &=
                complex->derivation == derivation_method::extension;
            current = schemas_.find_complex_type(complex->base_type_name);
          } else
            break;
        }
        for (auto it = content.rbegin(); it != content.rend(); ++it)
          if (!plan_group(**it, result)) return false;
        return true;
      }

      std::set<qname> active_attributes_;

      template <class Owner>
      void
      add_attributes(const Owner& owner, std::set<qname>& mentioned,
                     sample& result) {
        for (const auto& attr : owner.attributes()) {
          if (!mentioned.insert(attr.name).second || attr.prohibited ||
              (!attr.required && !options_.populate_optional))
            continue;
          auto value = attr.fixed_value ? attr.fixed_value : attr.default_value;
          auto name = attr.type_name;
          if (attr.is_reference) {
            if (auto* global = schemas_.find_attribute(attr.name)) {
              name = global->type_name();
              if (!value)
                value = global->fixed_value() ? global->fixed_value()
                                              : global->default_value();
            }
          }
          result.attributes.emplace_back(attr.name,
                                         value ? sample_value_plan{*value}
                                               : default_value_for_type(name));
        }
        for (const auto& ref : owner.attribute_group_refs()) {
          if (const auto* group = schemas_.find_attribute_group_def(ref.ref)) {
            if (!active_attributes_.insert(ref.ref).second)
              throw std::runtime_error("cyclic attribute group: " +
                                       ref.ref.local_name());
            add_attributes(*group, mentioned, result);
            active_attributes_.erase(ref.ref);
          }
        }
      }

      sample_value_plan
      default_value_for_type(const qname& name) const {
        if (auto candidate = sample_value(name))
          return std::move(*candidate);
        else
          throw std::runtime_error("no valid sample for union " +
                                   name.local_name());
      }

      std::optional<sample_value_plan>
      sample_value(const qname& name) const {
        auto current = name;
        std::set<qname> seen;
        while (!is_xsd_builtin(current)) {
          if (!seen.insert(current).second)
            throw std::runtime_error("cyclic simple type: " +
                                     current.local_name());
          const auto* st = schemas_.find_simple_type(current);
          if (!st) return sample_value_plan{"string"};
          const auto& facets = st->facets();
          if (!st->member_type_names().empty()) return union_value(name, *st);
          if (!facets.enumeration.empty())
            return sample_value_plan{facets.enumeration.front()};
          if (facets.min_inclusive)
            return sample_value_plan{*facets.min_inclusive};
          if (facets.length)
            return sample_value_plan{std::string(*facets.length, 'a')};
          if (facets.min_length)
            return sample_value_plan{std::string(*facets.min_length, 'a')};
          current = st->base_type_name();
        }
        return sample_value_plan{
            default_value_for_builtin(current.local_name()),
            current.local_name() == "ID"};
      }

      std::optional<sample_value_plan>
      union_value(const qname& name, const simple_type& type) const {
        auto check = validation::compile_simple_type(schemas_, name);
        for (const auto& member : type.member_type_names()) {
          if (auto candidate = sample_value(member);
              candidate &&
              !validation::compile_simple_type(schemas_, member)
                   .check(candidate->text) &&
              !check.check(candidate->text))
            return candidate;
        }
        return std::nullopt;
      }

      bool
      plan_group(const model_group& group, sample& parent) {
        if (!groups_.insert(&group).second) return false;
        const bool choice = group.compositor() == compositor_kind::choice;
        bool fits = !choice;
        for (const auto& p : group.particles()) {
          fits = plan_particle(p, parent);
          if (fits == choice) break;
        }
        groups_.erase(&group);
        return fits;
      }

      bool
      plan_particle(const particle& p, sample& parent) {
        const bool optional = p.occurs.min_occurs == 0;
        if (p.occurs.max_occurs == 0 ||
            (optional && !options_.populate_optional))
          return true;
        std::optional<sample> child;
        if (const auto* elem = std::get_if<element_decl>(&p.term)) {
          child = plan_element(*elem);
        } else if (const auto* ref = std::get_if<element_ref>(&p.term)) {
          if (const auto* resolved = schemas_.find_element(ref->ref))
            child = plan_element(*resolved);
        } else {
          const model_group* group = nullptr;
          if (const auto* ref = std::get_if<group_ref>(&p.term)) {
            if (const auto* def = schemas_.find_model_group_def(ref->ref))
              group = &def->group();
          } else if (const auto* nested =
                         std::get_if<std::unique_ptr<model_group>>(&p.term))
            group = nested->get();
          else
            return true; // wildcard
          sample nested;
          if (group && plan_group(*group, nested)) child = std::move(nested);
        }
        if (child) {
          child->count = optional ? 1 : p.occurs.min_occurs;
          parent.children.push_back(std::move(*child));
          return true;
        }
        return optional;
      }
    };

  } // namespace

  doc_generator::doc_generator(const schema_set& schemas,
                               doc_generator_options options)
      : schemas_(schemas), options_(options) {}

  void
  doc_generator::generate(const qname& element_name, xml_writer& writer) const {
    generator_impl impl(schemas_, options_);
    impl.generate(element_name, writer);
  }

} // namespace xb
