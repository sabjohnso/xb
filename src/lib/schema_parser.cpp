#include "xml_names.hpp"
#include <xb/namespace_uri.hpp>
#include <xb/schema_error.hpp>
#include <xb/schema_parser.hpp>

#include <xb/annotation.hpp>
#include <xb/assertion.hpp>
#include <xb/open_content.hpp>
#include <xb/type_alternative.hpp>

#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace xb {

  namespace {

    bool
    is_whitespace_only(std::string_view sv) {
      return !sv.empty() && std::all_of(sv.begin(), sv.end(), [](char c) {
        return c == ' ' || c == '\n' || c == '\r' || c == '\t';
      });
    }

    bool
    read_skip_ws(xml_reader& reader) {
      while (reader.read()) {
        if (reader.node_type() == xml_node_type::characters &&
            is_whitespace_only(reader.text()))
          continue;
        return true;
      }
      return false;
    }

    bool
    is_xs(const qname& name, const std::string& local) {
      return name.namespace_uri() == namespace_uri::xsd &&
             name.local_name() == local;
    }

    std::optional<std::string>
    opt_attr(xml_reader& reader, const std::string& local) {
      for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
        if (reader.attribute_name(i).local_name() == local &&
            reader.attribute_name(i).namespace_uri().empty()) {
          return std::string(reader.attribute_value(i));
        }
      }
      return std::nullopt;
    }

    std::string
    req_attr(xml_reader& reader, const std::string& local) {
      auto val = opt_attr(reader, local);
      if (!val.has_value()) {
        throw schema_input_error("schema_parser: missing required attribute '" +
                                 local + "' on <" + reader.name().local_name() +
                                 ">");
      }
      return val.value();
    }

    // The value of an xs:boolean text: "true" and "1" are true, "false" and
    // "0" are false.  The whitespace around the text is not part of the
    // value (whiteSpace is collapse).  Any other text is not a boolean, and
    // it is a parse error.
    bool
    parse_boolean(std::string_view text) {
      const auto first = text.find_first_not_of(" \t\n\r");
      const auto last = text.find_last_not_of(" \t\n\r");
      const auto value = first == std::string_view::npos
                             ? std::string_view()
                             : text.substr(first, last - first + 1);
      if (value == "true" || value == "1") {
        return true;
      } else if (value == "false" || value == "0") {
        return false;
      } else {
        throw schema_input_error("schema_parser: '" + std::string(text) +
                                 "' is not an xs:boolean value");
      }
    }

    // The xs:boolean attribute `local` of the open element.  An absent
    // attribute is false.
    bool
    bool_attr(xml_reader& reader, const std::string& local) {
      const auto value = opt_attr(reader, local);
      return value.has_value() && parse_boolean(*value);
    }

    // Resolve a prefixed QName string (e.g. "xs:string") using the reader's
    // namespace prefix bindings.
    qname
    resolve_qname(xml_reader& reader, const std::string& prefixed_name) {
      auto colon = prefixed_name.find(':');
      if (colon == std::string::npos) {
        // No prefix — resolve against the default namespace (xmlns="...")
        auto default_uri = reader.namespace_uri_for_prefix("");
        return qname(std::string(default_uri), prefixed_name);
      }
      std::string prefix = prefixed_name.substr(0, colon);
      std::string local = prefixed_name.substr(colon + 1);
      auto uri = reader.namespace_uri_for_prefix(prefix);
      if (uri.empty()) {
        // The 'xml' prefix is always bound per the XML Namespaces spec
        if (prefix == "xml") {
          uri = namespace_uri::xml;
        } else {
          throw schema_input_error("schema_parser: unknown namespace prefix '" +
                                   prefix + "'");
        }
      }
      return qname(std::string(uri), local);
    }

    // Skip to the end of the current element
    void
    skip_element(xml_reader& reader) {
      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          return;
        }
      }
    }

    // Parse xs:annotation element. Reader is on the xs:annotation start tag.
    // Returns the concatenated xs:documentation text.
    std::optional<annotation>
    parse_annotation(xml_reader& reader) {
      std::size_t depth = reader.depth();
      std::string doc;

      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() == xml_node_type::start_element &&
            reader.name().namespace_uri() == namespace_uri::xsd &&
            reader.name().local_name() == "documentation") {
          std::size_t doc_depth = reader.depth();
          while (read_skip_ws(reader)) {
            if (reader.node_type() == xml_node_type::end_element &&
                reader.depth() == doc_depth) {
              break;
            }
            if (reader.node_type() == xml_node_type::characters) {
              doc += reader.text();
            }
          }
        } else if (reader.node_type() == xml_node_type::start_element) {
          skip_element(reader);
        }
      }

      if (doc.empty()) return std::nullopt;

      // Trim leading/trailing whitespace
      auto start = doc.find_first_not_of(" \t\n\r");
      auto end = doc.find_last_not_of(" \t\n\r");
      if (start != std::string::npos) doc = doc.substr(start, end - start + 1);

      return annotation{std::move(doc)};
    }

    std::size_t
    schema_number(const std::string& text) {
      try {
        return std::stoull(text);
      } catch (const std::out_of_range&) {
        throw unsupported_schema("Schema number exceeds the supported range: " +
                                 text);
      }
    }

    // Parse occurrence attributes from a particle-bearing element
    occurrence
    parse_occurrence(xml_reader& reader) {
      occurrence o;
      auto min_str = opt_attr(reader, "minOccurs");
      if (min_str.has_value()) {
        o.min_occurs = schema_number(min_str.value());
      }
      auto max_str = opt_attr(reader, "maxOccurs");
      if (max_str.has_value()) {
        if (max_str.value() == "unbounded") {
          o.max_occurs = unbounded;
        } else {
          o.max_occurs = schema_number(max_str.value());
        }
      }
      return o;
    }

    void
    parse_exclusions(xml_reader& reader, const std::string& home, wildcard& w) {
      if (const auto excluded = opt_attr(reader, "notNamespace")) {
        if (opt_attr(reader, "namespace"))
          throw schema_input_error(
              "namespace and notNamespace are mutually exclusive");
        std::istringstream words(*excluded);
        for (std::string token; words >> token;) {
          if (token == "##local")
            token.clear();
          else if (token == "##targetNamespace")
            token = home;
          else if (token.starts_with("##"))
            throw schema_input_error("Invalid notNamespace token " + token);
          w.except_namespaces.push_back(token);
        }
        if (w.except_namespaces.empty())
          throw schema_input_error("Empty notNamespace");
      }
      if (const auto excluded = opt_attr(reader, "notQName")) {
        std::istringstream words(*excluded);
        for (std::string token; words >> token;) {
          if (token == "##definedSibling" &&
              is_xs(reader.name(), "anyAttribute"))
            throw schema_input_error(
                "##definedSibling is invalid on anyAttribute");
          if (token == "##defined" || token == "##definedSibling")
            throw unsupported_schema("notQName " + token);
          if (token.starts_with("##"))
            throw schema_input_error("Invalid notQName token " + token);
          w.except_names.push_back(resolve_qname(reader, token));
        }
      }
    }

    wildcard
    parse_wildcard_attrs(xml_reader& reader, const std::string& home) {
      wildcard w;
      parse_exclusions(reader, home, w);
      auto ns = opt_attr(reader, "namespace");
      if (ns.has_value()) {
        if (ns.value() == "##any") {
          w.ns_constraint = wildcard_ns_constraint::any;
        } else if (ns.value() == "##other") {
          w.ns_constraint = wildcard_ns_constraint::other;
        } else {
          w.ns_constraint = wildcard_ns_constraint::enumerated;
          // Space-separated list of URIs
          std::istringstream iss(ns.value());
          std::string uri;
          while (iss >> uri) {
            w.namespaces.push_back(uri);
          }
        }
      }
      auto pc = opt_attr(reader, "processContents");
      if (pc.has_value()) {
        if (pc.value() == "strict") {
          w.process = process_contents::strict;
        } else if (pc.value() == "lax") {
          w.process = process_contents::lax;
        } else if (pc.value() == "skip") {
          w.process = process_contents::skip;
        }
      }
      return w;
    }

    // The first xs:any child of the open element, as a wildcard.  The reader
    // is on the start tag of the parent, and it is on the end tag after the
    // call.
    wildcard
    parse_wildcard_child(xml_reader& reader, const std::string& home) {
      wildcard w;
      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (is_xs(reader.name(), "any")) {
          w = parse_wildcard_attrs(reader, home);
        }
        skip_element(reader);
      }
      return w;
    }

    // Parse xs:openContent.  The reader is on the start tag.
    open_content
    parse_open_content(xml_reader& reader, const std::string& home) {
      auto mode_str = opt_attr(reader, "mode").value_or("interleave");
      open_content_mode mode = open_content_mode::interleave;
      if (mode_str == "suffix") {
        mode = open_content_mode::suffix;
      } else if (mode_str == "none") {
        mode = open_content_mode::none;
      }
      return open_content{mode, parse_wildcard_child(reader, home)};
    }

    // The mode of an xs:whiteSpace facet.  A value that is not a mode is a
    // parse error.
    whitespace_mode
    parse_whitespace_mode(const std::string& value) {
      if (value == "preserve") {
        return whitespace_mode::preserve;
      } else if (value == "replace") {
        return whitespace_mode::replace;
      } else if (value == "collapse") {
        return whitespace_mode::collapse;
      } else {
        throw schema_input_error("schema_parser: '" + value +
                                 "' is not a whiteSpace value");
      }
    }

    // The type can be defined later. Capture bindings for all possible
    // QName tokens (also for a list or union) before leaving the start tag.
    value_namespaces
    bindings_of(xml_reader& reader, const std::optional<std::string>& value) {
      value_namespaces ns;
      if (value) {
        std::istringstream input(*value);
        for (std::string token; input >> token;) {
          const auto colon = token.find(':');
          auto prefix =
              colon == token.npos ? std::string{} : token.substr(0, colon);
          const auto uri = reader.namespace_uri_for_prefix(prefix);
          if (!uri.empty()) ns.bindings.emplace(prefix, uri);
        }
      }
      return ns;
    }

    // Parse a facet element inside xs:restriction
    void
    parse_facet(xml_reader& reader, facet_set& facets) {
      const auto& local = reader.name().local_name();
      auto value = opt_attr(reader, "value");

      if (local == "enumeration") {
        facets.enumeration_namespaces.push_back(bindings_of(reader, value));
        facets.enumeration.push_back(value.value_or(""));
      } else if (local == "pattern") {
        facets.patterns.push_back(req_attr(reader, "value"));
      } else if (local == "explicitTimezone") {
        if (value == "required")
          facets.explicit_timezone = timezone_rule::required;
        else if (value == "prohibited")
          facets.explicit_timezone = timezone_rule::prohibited;
        else if (value == "optional")
          facets.explicit_timezone = timezone_rule::optional;
        else
          throw schema_input_error("Invalid explicitTimezone facet");
      } else if (local == "whiteSpace") {
        facets.whitespace = parse_whitespace_mode(req_attr(reader, "value"));
      } else if (local == "minInclusive") {
        facets.min_inclusive = value;
      } else if (local == "maxInclusive") {
        facets.max_inclusive = value;
      } else if (local == "minExclusive") {
        facets.min_exclusive = value;
      } else if (local == "maxExclusive") {
        facets.max_exclusive = value;
      } else if (local == "length") {
        facets.length = schema_number(value.value_or("0"));
      } else if (local == "minLength") {
        facets.min_length = schema_number(value.value_or("0"));
      } else if (local == "maxLength") {
        facets.max_length = schema_number(value.value_or("0"));
      } else if (local == "totalDigits") {
        facets.total_digits = schema_number(value.value_or("0"));
      } else if (local == "fractionDigits") {
        facets.fraction_digits = schema_number(value.value_or("0"));
      }
    }

    derivation_controls
    controls(xml_reader& reader, const std::string& attr,
             derivation_controls fallback = {}) {
      const auto text = opt_attr(reader, attr);
      if (!text) return fallback;
      derivation_controls result;
      std::istringstream words(*text);
      for (std::string token; words >> token;) {
        if (token == "#all") {
          if (result != derivation_controls{} || words >> token)
            throw schema_input_error("#all must occur alone in " + attr);
          return {true, true, true, true, true};
        } else if (token == "extension")
          result.extension = true;
        else if (token == "restriction")
          result.restriction = true;
        else if (token == "substitution" && attr.starts_with("block"))
          result.substitution = true;
        else if (token == "list" && attr.starts_with("final"))
          result.list = true;
        else if (token == "union" && attr.starts_with("final"))
          result.union_type = true;
        else
          throw schema_input_error("Invalid " + attr + " token " + token);
      }
      return result;
    }

    // The namespace context of one xs:schema element.  It is a value that
    // does not change, with a read-only view of the schema that the parser
    // builds (the named types that the parser has read so far).
    //
    // Laws (XSD 1.1, sections 3.2.2 and 3.3.2):
    //   - A local declaration is in the target namespace when its form is
    //     "qualified", or when it has no form and the matching schema
    //     default is "qualified".  Otherwise it has no namespace.
    //   - A form attribute always overrides the schema default.
    struct schema_scope {
      std::string target_namespace;
      bool elements_qualified = false;
      bool attributes_qualified = false;
      const schema* declared = nullptr;
      std::optional<qname> default_attributes = std::nullopt;
      std::string xpath_default = {};

      // Name of a local element declaration with the given form attribute.
      qname
      local_element_name(const std::string& name,
                         const std::optional<std::string>& form) const {
        return local_name(name, form, elements_qualified);
      }

      // Name of a local attribute declaration with the given form attribute.
      qname
      local_attribute_name(const std::string& name,
                           const std::optional<std::string>& form) const {
        return local_name(name, form, attributes_qualified);
      }

      // True when a named type (simple or complex) has the name.
      bool
      declares_type(const qname& name) const {
        return declared != nullptr &&
               (std::any_of(declared->simple_types().begin(),
                            declared->simple_types().end(),
                            [&](const auto& t) { return t.name() == name; }) ||
                std::any_of(declared->complex_types().begin(),
                            declared->complex_types().end(),
                            [&](const auto& t) { return t.name() == name; }));
      }

    private:
      qname
      local_name(const std::string& name,
                 const std::optional<std::string>& form,
                 bool default_qualified) const {
        bool qualified =
            form.has_value() ? form.value() == "qualified" : default_qualified;
        if (qualified) {
          return qname(target_namespace, name);
        } else {
          return qname("", name);
        }
      }
    };

    // -- The names of the anonymous types
    //
    // Laws:
    //   - The name of an anonymous type is the first of `base`, `base_2`,
    //     `base_3` and so on, that no named type and no other anonymous type
    //     has.
    //   - The exception: an anonymous type of the same kind with the same
    //     definition has the name already.  Then it is the same type and the
    //     parser does not add a second one.

    // What a name is, in the types that exist so far.
    enum class name_use {
      free, // no type has the name
      same, // an anonymous type of the same kind has the name and the
            // definition of the new type
      taken // another type has the name
    };

    struct anonymous_placement {
      std::string name;
      bool reused = false;
    };

    template <typename Type>
    bool
    has_type_named(const std::vector<Type>& types, const qname& name) {
      return std::any_of(types.begin(), types.end(),
                         [&](const Type& t) { return t.name() == name; });
    }

    // The use of `name` for the anonymous type `candidate`.  `same_kind` are
    // the anonymous types of the kind of `candidate`.  `other_kind` are the
    // anonymous types of the other kind.
    template <typename Type, typename Other>
    name_use
    use_of_name(const schema_scope& scope, const qname& name,
                const std::vector<Type>& same_kind, const Type& candidate,
                const std::vector<Other>& other_kind) {
      const auto found =
          std::find_if(same_kind.begin(), same_kind.end(),
                       [&](const Type& t) { return t.name() == name; });
      if (found != same_kind.end()) {
        return found->same_definition(candidate) ? name_use::same
                                                 : name_use::taken;
      } else if (scope.declares_type(name) ||
                 has_type_named(other_kind, name)) {
        return name_use::taken;
      } else {
        return name_use::free;
      }
    }

    // The first name from `base`, `base_2`, `base_3`, ... that is free, or
    // the first name that the same type has.  `use_of` gives the use of a
    // name.
    template <typename UseOf>
    anonymous_placement
    place_anonymous_type(const schema_scope& scope, const std::string& base,
                         UseOf use_of) {
      for (unsigned suffix = 1;; ++suffix) {
        const std::string name =
            suffix == 1 ? base : base + "_" + std::to_string(suffix);
        const name_use use = use_of(qname(scope.target_namespace, name));
        if (use != name_use::taken) { return {name, use == name_use::same}; }
      }
    }

    // Adds the anonymous complex type `type` to `complexes` with a name
    // that starts with `base`.  Returns the name.  A type with the same
    // definition and a name from `base` is not added a second time.
    qname
    add_anonymous_complex_type(const schema_scope& scope,
                               const std::string& base, complex_type type,
                               const std::vector<simple_type>& simples,
                               std::vector<complex_type>& complexes) {
      const auto placed =
          place_anonymous_type(scope, base, [&](const qname& name) {
            return use_of_name(scope, name, complexes, type, simples);
          });
      const qname name(scope.target_namespace, placed.name);
      if (!placed.reused) {
        type.set_name(name);
        complexes.push_back(std::move(type));
      }
      return name;
    }

    // The same for an anonymous simple type.
    qname
    add_anonymous_simple_type(const schema_scope& scope,
                              const std::string& base, simple_type type,
                              std::vector<simple_type>& simples,
                              const std::vector<complex_type>& complexes) {
      const auto placed =
          place_anonymous_type(scope, base, [&](const qname& name) {
            return use_of_name(scope, name, simples, type, complexes);
          });
      const qname name(scope.target_namespace, placed.name);
      if (!placed.reused) {
        type.set_name(name);
        simples.push_back(std::move(type));
      }
      return name;
    }

    // Throws when a named type of the schema has the name of one of the
    // anonymous `types`.
    template <typename Type>
    void
    require_unused_names(const schema_scope& scope,
                         const std::vector<Type>& types) {
      const auto clash =
          std::find_if(types.begin(), types.end(), [&](const Type& type) {
            return scope.declares_type(type.name());
          });
      if (clash == types.end()) {
        return;
      } else {
        throw schema_input_error("schema_parser: the anonymous type '" +
                                 clash->name().local_name() +
                                 "' has the name of a named type");
      }
    }

    // Law: after the call, no named type has the name of an anonymous type,
    // or the call has thrown.  The named types are in the schema of `scope`,
    // and the anonymous types are not.
    void
    require_no_named_type_with_anonymous_name(
        const schema_scope& scope, const std::vector<simple_type>& simples,
        const std::vector<complex_type>& complexes) {
      require_unused_names(scope, simples);
      require_unused_names(scope, complexes);
    }

    // Result of parsing an xs:restriction element for a simple type.
    struct restriction_result {
      qname base_type;
      facet_set facets;
      std::vector<assertion> assertions;
    };

    // Forward declaration — parse_restriction and parse_simple_type are
    // mutually recursive (a restriction can have an inline base simple type,
    // and a simple type can contain a restriction).
    simple_type
    parse_simple_type(xml_reader& reader, const schema_scope& scope,
                      const std::string& name,
                      std::vector<simple_type>& anon_simple_types,
                      const std::vector<complex_type>& anon_complex_types);

    // Register an anonymous simple type with deduplication.  The name of the
    // type is not the name of an anonymous complex type.
    qname
    register_anon_simple_type(
        const schema_scope& scope, simple_type st,
        std::vector<simple_type>& anon_simple_types,
        const std::vector<complex_type>& anon_complex_types) {
      const std::string base = st.name().local_name();
      return add_anonymous_simple_type(scope, base, std::move(st),
                                       anon_simple_types, anon_complex_types);
    }

    // Parse the children of an xs:restriction element for a simple type.
    // When the 'base' attribute is absent, the base type is defined as an
    // inline <xs:simpleType> child (Bug 3).
    restriction_result
    parse_restriction(xml_reader& reader, const schema_scope& scope,
                      const std::string& parent_name,
                      std::vector<simple_type>& anon_simple_types,
                      const std::vector<complex_type>& anon_complex_types) {
      auto base_str = opt_attr(reader, "base");
      qname base_type;
      if (base_str.has_value()) {
        base_type = resolve_qname(reader, base_str.value());
      }
      facet_set facets;
      std::vector<assertion> assertions;

      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() == xml_node_type::start_element &&
            reader.name().namespace_uri() == namespace_uri::xsd) {
          if (reader.name().local_name() == "simpleType" &&
              base_type.local_name().empty()) {
            // Inline base type (Bug 3)
            std::string synth = parent_name + "_base";
            auto st = parse_simple_type(reader, scope, synth, anon_simple_types,
                                        anon_complex_types);
            base_type = register_anon_simple_type(
                scope, std::move(st), anon_simple_types, anon_complex_types);
          } else if (reader.name().local_name() == "assertion") {
            auto test = req_attr(reader, "test");
            assertions.push_back({std::move(test)});
            skip_element(reader);
          } else {
            parse_facet(reader, facets);
            skip_element(reader);
          }
        }
      }

      return {std::move(base_type), std::move(facets), std::move(assertions)};
    }

    // Parse xs:simpleType.
    // anon_simple_types collects any synthesized anonymous types that arise
    // from inline children (list item types, union member types, restriction
    // base types).
    simple_type
    parse_simple_type(xml_reader& reader, const schema_scope& scope,
                      const std::string& name,
                      std::vector<simple_type>& anon_simple_types,
                      const std::vector<complex_type>& anon_complex_types) {
      std::size_t depth = reader.depth();

      const auto final =
          controls(reader, "final", scope.declared->final_default());
      simple_type_variety variety = simple_type_variety::atomic;
      qname base_type;
      facet_set facets;
      std::optional<qname> item_type;
      std::vector<qname> member_types;
      std::vector<assertion> assertions;
      std::optional<annotation> ann;

      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }

        const auto& local = reader.name().local_name();

        if (local == "annotation") {
          ann = parse_annotation(reader);
        } else if (local == "restriction") {
          variety = simple_type_variety::atomic;
          auto result = parse_restriction(
              reader, scope, name, anon_simple_types, anon_complex_types);
          base_type = std::move(result.base_type);
          facets = std::move(result.facets);
          assertions = std::move(result.assertions);
        } else if (local == "list") {
          variety = simple_type_variety::list;
          auto item_str = opt_attr(reader, "itemType");
          if (item_str.has_value()) {
            item_type = resolve_qname(reader, item_str.value());
            skip_element(reader);
          } else {
            // Bug 1: parse inline item type child
            std::size_t list_depth = reader.depth();
            while (read_skip_ws(reader)) {
              if (reader.node_type() == xml_node_type::end_element &&
                  reader.depth() == list_depth)
                break;
              if (reader.node_type() != xml_node_type::start_element) continue;
              if (reader.name().namespace_uri() == namespace_uri::xsd &&
                  reader.name().local_name() == "simpleType") {
                std::string synth = name + "_item";
                auto st =
                    parse_simple_type(reader, scope, synth, anon_simple_types,
                                      anon_complex_types);
                item_type = register_anon_simple_type(scope, std::move(st),
                                                      anon_simple_types,
                                                      anon_complex_types);
              } else {
                skip_element(reader);
              }
            }
          }
        } else if (local == "union") {
          variety = simple_type_variety::union_type;
          auto members_str = opt_attr(reader, "memberTypes");
          if (members_str.has_value()) {
            std::istringstream iss(members_str.value());
            std::string token;
            while (iss >> token) {
              member_types.push_back(resolve_qname(reader, token));
            }
          }
          // Bug 2: parse inline member type children (may coexist with
          // memberTypes attribute)
          std::size_t union_depth = reader.depth();
          unsigned member_idx = 0;
          while (read_skip_ws(reader)) {
            if (reader.node_type() == xml_node_type::end_element &&
                reader.depth() == union_depth)
              break;
            if (reader.node_type() != xml_node_type::start_element) continue;
            if (reader.name().namespace_uri() == namespace_uri::xsd &&
                reader.name().local_name() == "simpleType") {
              std::string synth =
                  name + "_member_" + std::to_string(member_idx++);
              auto st = parse_simple_type(
                  reader, scope, synth, anon_simple_types, anon_complex_types);
              member_types.push_back(register_anon_simple_type(
                  scope, std::move(st), anon_simple_types, anon_complex_types));
            } else {
              skip_element(reader);
            }
          }
        } else {
          skip_element(reader);
        }
      }

      auto st = simple_type(qname(scope.target_namespace, name), variety,
                            std::move(base_type), std::move(facets),
                            std::move(item_type), std::move(member_types),
                            std::move(assertions));
      st.set_final_controls(final);
      if (ann) st.set_doc_annotation(std::move(*ann));
      return st;
    }

    const element_decl*
    find_declared(const std::vector<element_decl>& elements,
                  const qname& name) {
      const auto found =
          std::find_if(elements.begin(), elements.end(),
                       [&](const auto& e) { return e.name() == name; });
      return found == elements.end() ? nullptr : &*found;
    }

    // An element with a substitution group and no type has the type of the
    // head of the group (XSD 1.1, 3.3.2.3).  The head can have a head too.
    // The grammar compiler resolves heads from other schema documents
    // once the complete set of declarations is available.
    void
    inherit_substitution_group_types(std::vector<element_decl>& elements,
                                     const std::vector<bool>& has_no_type) {
      for (std::size_t i = 0; i < elements.size(); ++i) {
        if (has_no_type[i] && elements[i].substitution_group()) {
          const element_decl* head =
              find_declared(elements, *elements[i].substitution_group());
          std::size_t steps = 0;
          while (head != nullptr &&
                 has_no_type[std::size_t(head - elements.data())] &&
                 head->substitution_group() && steps++ < elements.size()) {
            head = find_declared(elements, *head->substitution_group());
          }
          // More steps than elements: the groups are a cycle.
          if (head != nullptr && steps <= elements.size()) {
            elements[i].set_type_name(head->type_name());
          }
        }
      }
    }

    // Parse an <xs:attribute> element that appears inside a complex type,
    // content derivation, or attribute group.  Handles three cases:
    //   1. ref="..." — attribute reference
    //   2. name="..." type="..." — named attribute with type reference
    //   3. name="..." with inline <xs:simpleType> child (Bug 5)
    attribute_use
    parse_attribute_use(xml_reader& reader, const schema_scope& scope,
                        std::vector<simple_type>& anon_simple_types,
                        const std::vector<complex_type>& anon_complex_types) {
      auto ref_str = opt_attr(reader, "ref");
      if (ref_str.has_value()) {
        auto ref_name = resolve_qname(reader, ref_str.value());
        auto use = opt_attr(reader, "use");
        bool req = use.has_value() && use.value() == "required";
        auto def = opt_attr(reader, "default");
        auto fix = opt_attr(reader, "fixed");
        auto ns = bindings_of(reader, fix ? fix : def);
        skip_element(reader);
        return attribute_use{ref_name, qname{},
                             req,      def,
                             fix,      use.value_or("") == "prohibited",
                             true,     std::move(ns)};
      }

      auto aname = req_attr(reader, "name");
      auto atype_str = opt_attr(reader, "type");
      auto form = opt_attr(reader, "form");
      qname atype;
      if (atype_str.has_value()) {
        atype = resolve_qname(reader, atype_str.value());
      }
      auto use = opt_attr(reader, "use");
      bool req = use.has_value() && use.value() == "required";
      auto def = opt_attr(reader, "default");
      auto fix = opt_attr(reader, "fixed");
      auto ns = bindings_of(reader, fix ? fix : def);

      if (!atype_str.has_value()) {
        // Bug 5: look for inline <xs:simpleType> child
        std::size_t attr_depth = reader.depth();
        while (read_skip_ws(reader)) {
          if (reader.node_type() == xml_node_type::end_element &&
              reader.depth() == attr_depth)
            break;
          if (reader.node_type() != xml_node_type::start_element) continue;
          if (reader.name().namespace_uri() == namespace_uri::xsd &&
              reader.name().local_name() == "simpleType") {
            std::string synth = aname + "_type";
            auto st = parse_simple_type(reader, scope, synth, anon_simple_types,
                                        anon_complex_types);
            atype = register_anon_simple_type(
                scope, std::move(st), anon_simple_types, anon_complex_types);
          } else {
            skip_element(reader);
          }
        }
      } else {
        skip_element(reader);
      }

      return attribute_use{scope.local_attribute_name(aname, form),
                           atype,
                           req,
                           def,
                           fix,
                           use.value_or("") == "prohibited",
                           false,
                           std::move(ns)};
    }

    // Forward declarations for parse_complex_type_body (needed by
    // parse_alternatives for inline complex type alternatives).
    void
    parse_complex_type_body(
        xml_reader& reader, const schema_scope& scope, content_type& content,
        std::vector<attribute_use>& attributes,
        std::vector<attribute_group_ref>& attr_group_refs,
        std::optional<wildcard>& attr_wildcard, bool& is_mixed,
        std::vector<simple_type>& anon_simple_types,
        std::vector<complex_type>& anon_complex_types,
        std::optional<open_content>& oc, std::vector<assertion>& assertions,
        std::optional<annotation>* out_annotation = nullptr);

    // Parse the anonymous xs:complexType on which the reader is.  The
    // result has no name: the caller gives it one.
    complex_type
    parse_anonymous_complex_type(
        xml_reader& reader, const schema_scope& scope,
        std::vector<simple_type>& anon_simple_types,
        std::vector<complex_type>& anon_complex_types) {
      const auto block =
          controls(reader, "block", scope.declared->block_default());
      const auto final =
          controls(reader, "final", scope.declared->final_default());
      bool mixed = bool_attr(reader, "mixed");
      content_type content;
      std::vector<attribute_use> attributes;
      std::vector<attribute_group_ref> attribute_group_refs;
      std::optional<wildcard> attribute_wildcard;
      std::optional<open_content> oc;
      std::vector<assertion> assertions;
      parse_complex_type_body(reader, scope, content, attributes,
                              attribute_group_refs, attribute_wildcard, mixed,
                              anon_simple_types, anon_complex_types, oc,
                              assertions);
      auto ct = complex_type(
          qname(), false, mixed, std::move(content), std::move(attributes),
          std::move(attribute_group_refs), std::move(attribute_wildcard),
          std::move(oc), std::move(assertions));
      ct.set_block_controls(block);
      ct.set_final_controls(final);
      return ct;
    }

    // Parse one xs:alternative.  The reader is on the start tag.  The type
    // is the type attribute or an inline type (Bug 4).  The inline type is
    // named from `elem_name` and `alt_idx`.  The result is empty when the
    // alternative has neither.
    std::optional<type_alternative>
    parse_alternative(xml_reader& reader, const schema_scope& scope,
                      const std::string& elem_name, unsigned alt_idx,
                      std::vector<simple_type>& anon_simple_types,
                      std::vector<complex_type>& anon_complex_types) {
      auto test = opt_attr(reader, "test");
      auto type_str = opt_attr(reader, "type");
      std::optional<type_alternative> result;
      if (type_str.has_value()) {
        qname type_name = resolve_qname(reader, type_str.value());
        skip_element(reader);
        result = type_alternative{test, type_name};
      } else {
        std::string synth = elem_name + "_alt_" + std::to_string(alt_idx);
        std::optional<qname> inline_type;
        std::size_t alt_depth = reader.depth();
        while (read_skip_ws(reader)) {
          if (reader.node_type() == xml_node_type::end_element &&
              reader.depth() == alt_depth)
            break;
          if (reader.node_type() != xml_node_type::start_element) continue;
          if (reader.name().namespace_uri() != namespace_uri::xsd) {
            skip_element(reader);
            continue;
          }
          if (reader.name().local_name() == "simpleType") {
            auto st = parse_simple_type(reader, scope, synth, anon_simple_types,
                                        anon_complex_types);
            inline_type = add_anonymous_simple_type(scope, synth, std::move(st),
                                                    anon_simple_types,
                                                    anon_complex_types);
          } else if (reader.name().local_name() == "complexType") {
            auto ct = parse_anonymous_complex_type(
                reader, scope, anon_simple_types, anon_complex_types);
            inline_type = add_anonymous_complex_type(
                scope, synth, std::move(ct), anon_simple_types,
                anon_complex_types);
          } else {
            skip_element(reader);
          }
        }
        if (inline_type) { result = type_alternative{test, *inline_type}; }
      }
      return result;
    }

    std::string
    xpath_namespace(xml_reader& reader, const schema_scope& scope) {
      auto uri = opt_attr(reader, "xpathDefaultNamespace")
                     .value_or(scope.xpath_default);
      if (uri == "##local") uri.clear();
      if (uri == "##targetNamespace") uri = scope.target_namespace;
      if (uri == "##defaultNamespace")
        uri = reader.namespace_uri_for_prefix("");
      return uri;
    }

    identity_query
    parse_query(xml_reader& reader, bool field, const schema_scope& scope) {
      identity_query result;
      std::istringstream branches(req_attr(reader, "xpath"));
      const auto uri = xpath_namespace(reader, scope);
      for (std::string branch; std::getline(branches, branch, '|');) {
        auto& path = result.emplace_back();
        branch.erase(std::remove_if(branch.begin(), branch.end(),
                                    [](char c) {
                                      return c == ' ' || c == '\t' ||
                                             c == '\n' || c == '\r';
                                    }),
                     branch.end());
        if (branch.starts_with(".//")) {
          path.descendants = true;
          branch.erase(0, 3);
        }
        if (branch.empty() || branch.ends_with('/'))
          throw schema_input_error("Empty XPath step");
        std::istringstream steps(branch);
        for (std::string name; std::getline(steps, name, '/');) {
          if (path.attribute)
            throw schema_input_error(
                "An attribute must be the last field step");
          if (name.starts_with("child::")) name.erase(0, 7);
          if (name.starts_with("attribute::")) name = "@" + name.substr(11);
          if (name == ".") continue;
          if (field && name.starts_with('@')) {
            path.attribute = true;
            name.erase(0, 1);
          }
          const auto colon = name.find(':');
          const auto local = name.substr(colon == name.npos ? 0 : colon + 1);
          if (local != "*" && !is_ncname(local))
            throw schema_input_error("Invalid identity XPath step " + name);
          if (colon != name.npos) {
            path.steps.push_back(resolve_qname(reader, name));
          } else {
            path.steps.emplace_back(path.attribute || name == "*" ? "" : uri,
                                    name);
          }
        }
      }
      skip_element(reader);
      return result;
    }

    bool
    read_identity(xml_reader& reader, const schema_scope& scope,
                  std::vector<identity_constraint>& rules) {
      const auto& tag = reader.name().local_name();
      if (tag != "key" && tag != "unique" && tag != "keyref") return false;
      if (opt_attr(reader, "ref"))
        throw unsupported_schema(
            "Identity constraint references are unsupported");
      auto& rule = rules.emplace_back();
      rule.kind = tag == "key"      ? identity_kind::key
                  : tag == "unique" ? identity_kind::unique
                                    : identity_kind::keyref;
      rule.name = qname(scope.target_namespace, req_attr(reader, "name"));
      if (rule.kind == identity_kind::keyref)
        rule.refer = resolve_qname(reader, req_attr(reader, "refer"));
      const auto depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth)
          break;
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name() == qname(namespace_uri::xsd, "selector"))
          rule.selector = parse_query(reader, false, scope);
        else if (reader.name() == qname(namespace_uri::xsd, "field"))
          rule.fields.push_back(parse_query(reader, true, scope));
        else
          skip_element(reader);
      }
      if (rule.selector.empty() || rule.fields.empty())
        throw schema_input_error(
            "Missing selector or field in identity constraint");
      return true;
    }

    // Parse xs:alternative children of an element declaration.
    // The reader must be positioned on the xs:element start tag.
    // Reads children and returns any xs:alternative elements found.
    // Optionally captures annotation if present.
    std::vector<type_alternative>
    parse_alternatives(xml_reader& reader, std::size_t elem_depth,
                       const schema_scope& scope, const std::string& elem_name,
                       std::vector<simple_type>& anon_simple_types,
                       std::vector<complex_type>& anon_complex_types,
                       std::vector<identity_constraint>& ids,
                       std::optional<annotation>* out_annotation = nullptr) {
      std::vector<type_alternative> alts;
      unsigned alt_idx = 0;
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == elem_depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }
        if (reader.name().local_name() == "annotation") {
          auto ann = parse_annotation(reader);
          if (ann && out_annotation) *out_annotation = std::move(*ann);
        } else if (reader.name().local_name() == "alternative") {
          auto alternative =
              parse_alternative(reader, scope, elem_name, alt_idx,
                                anon_simple_types, anon_complex_types);
          if (alternative) { alts.push_back(std::move(*alternative)); }
          ++alt_idx;
        } else if (!read_identity(reader, scope, ids)) {
          skip_element(reader);
        }
      }
      return alts;
    }

    // What an xs:element declaration has in its children.
    struct element_content {
      qname type_name; // xs:anyType when the schema gives no type
      bool typed = false;
      std::vector<type_alternative> alternatives;
      std::vector<identity_constraint> ids;
      std::optional<annotation> doc;
    };

    // Parse the children of an xs:element declaration: the annotation, an
    // anonymous type, and the alternatives.  The reader is on the start tag
    // and it is on the end tag after the call.  The caller must read all
    // attributes of the element before the call (a reader that is on an end
    // tag has no attributes).  `declared_type` is the type attribute.
    element_content
    parse_element_content(xml_reader& reader, const schema_scope& scope,
                          const std::string& name,
                          const std::optional<qname>& declared_type,
                          std::vector<simple_type>& anon_simple_types,
                          std::vector<complex_type>& anon_complex_types) {
      element_content content;
      if (declared_type) {
        content.type_name = *declared_type;
        content.typed = true;
        content.alternatives = parse_alternatives(
            reader, reader.depth(), scope, name, anon_simple_types,
            anon_complex_types, content.ids, &content.doc);
      } else {
        const std::string base = name + "_type";
        unsigned alt_idx = 0;
        std::size_t depth = reader.depth();
        while (read_skip_ws(reader)) {
          if (reader.node_type() == xml_node_type::end_element &&
              reader.depth() == depth) {
            break;
          }
          if (reader.node_type() != xml_node_type::start_element) continue;
          if (reader.name().namespace_uri() != namespace_uri::xsd) {
            skip_element(reader);
            continue;
          }

          const auto& local = reader.name().local_name();
          if (local == "annotation") {
            auto ann = parse_annotation(reader);
            if (ann) content.doc = std::move(*ann);
          } else if (local == "simpleType") {
            auto st = parse_simple_type(reader, scope, base, anon_simple_types,
                                        anon_complex_types);
            content.type_name = add_anonymous_simple_type(
                scope, base, std::move(st), anon_simple_types,
                anon_complex_types);
            content.typed = true;
          } else if (local == "complexType") {
            auto ct = parse_anonymous_complex_type(
                reader, scope, anon_simple_types, anon_complex_types);
            content.type_name = add_anonymous_complex_type(
                scope, base, std::move(ct), anon_simple_types,
                anon_complex_types);
            content.typed = true;
          } else if (local == "alternative") {
            auto alternative =
                parse_alternative(reader, scope, name, alt_idx++,
                                  anon_simple_types, anon_complex_types);
            if (alternative) {
              content.alternatives.push_back(std::move(*alternative));
            }
          } else if (!read_identity(reader, scope, content.ids)) {
            skip_element(reader);
          }
        }
        if (!content.typed) {
          content.type_name = qname(namespace_uri::xsd, "anyType");
        }
      }
      return content;
    }

    // Parse a particle's term (element, element ref, group ref, nested
    // compositor, or wildcard) from inside a compositor
    particle
    parse_particle(xml_reader& reader, const schema_scope& scope,
                   std::vector<simple_type>& anon_simple_types,
                   std::vector<complex_type>& anon_complex_types);

    // Parse a model group (sequence, choice, all) and its particle children
    model_group
    parse_compositor(xml_reader& reader, compositor_kind kind,
                     const schema_scope& scope,
                     std::vector<simple_type>& anon_simple_types,
                     std::vector<complex_type>& anon_complex_types) {
      model_group mg(kind);
      std::size_t depth = reader.depth();

      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }

        if (reader.name().local_name() != "annotation") {
          mg.add_particle(parse_particle(reader, scope, anon_simple_types,
                                         anon_complex_types));
        } else {
          skip_element(reader);
        }
      }

      return mg;
    }

    // Parse a local xs:element declaration (an element without ref).  The
    // reader is on the start tag.
    element_decl
    parse_local_element(xml_reader& reader, const schema_scope& scope,
                        std::vector<simple_type>& anon_simple_types,
                        std::vector<complex_type>& anon_complex_types) {
      // The attributes must be read before the children (the reader holds
      // the attributes of the open element only).
      auto name = req_attr(reader, "name");
      auto type_str = opt_attr(reader, "type");
      auto form = opt_attr(reader, "form");
      auto default_value = opt_attr(reader, "default");
      auto fixed_value = opt_attr(reader, "fixed");
      auto ns = bindings_of(reader, fixed_value ? fixed_value : default_value);
      const auto block =
          controls(reader, "block", scope.declared->block_default());
      const bool nillable = bool_attr(reader, "nillable");
      const bool abstract = bool_attr(reader, "abstract");
      std::optional<qname> declared_type;
      if (type_str.has_value()) {
        declared_type = resolve_qname(reader, type_str.value());
      }

      auto content =
          parse_element_content(reader, scope, name, declared_type,
                                anon_simple_types, anon_complex_types);
      auto decl =
          element_decl(scope.local_element_name(name, form), content.type_name,
                       nillable, abstract, default_value, fixed_value,
                       std::nullopt, std::move(content.alternatives));
      decl.set_namespaces(std::move(ns));
      decl.set_identities(std::move(content.ids));
      decl.set_block_controls(block);
      return decl;
    }

    // Parse a top compositor of a complex type (the reader is on the
    // start tag of the sequence, choice or all).  The occurrence of the
    // compositor is kept: when it is not 1 to 1, the result is a sequence
    // with the compositor as its only particle.
    model_group
    parse_top_compositor(xml_reader& reader, compositor_kind kind,
                         const schema_scope& scope,
                         std::vector<simple_type>& anon_simple_types,
                         std::vector<complex_type>& anon_complex_types) {
      const occurrence occurs = parse_occurrence(reader);
      model_group group = parse_compositor(
          reader, kind, scope, anon_simple_types, anon_complex_types);
      if (occurs == occurrence{}) {
        return group;
      } else {
        model_group wrapper(compositor_kind::sequence);
        wrapper.add_particle(
            particle(std::make_unique<model_group>(std::move(group)), occurs));
        return wrapper;
      }
    }

    particle
    parse_particle(xml_reader& reader, const schema_scope& scope,
                   std::vector<simple_type>& anon_simple_types,
                   std::vector<complex_type>& anon_complex_types) {
      occurrence occurs = parse_occurrence(reader);
      const auto& local = reader.name().local_name();

      if (local == "element") {
        auto ref_str = opt_attr(reader, "ref");
        if (ref_str.has_value()) {
          auto ref_qname = resolve_qname(reader, ref_str.value());
          skip_element(reader);
          return particle(element_ref{ref_qname}, occurs);
        }

        return particle(parse_local_element(reader, scope, anon_simple_types,
                                            anon_complex_types),
                        occurs);
      }

      if (local == "group") {
        auto ref_str = req_attr(reader, "ref");
        auto ref_qname = resolve_qname(reader, ref_str);
        skip_element(reader);
        return particle(group_ref{ref_qname}, occurs);
      }

      if (local == "any") {
        auto w = parse_wildcard_attrs(reader, scope.target_namespace);
        skip_element(reader);
        return particle(std::move(w), occurs);
      }

      if (local == "sequence" || local == "choice" || local == "all") {
        compositor_kind ck = compositor_kind::sequence;
        if (local == "choice") ck = compositor_kind::choice;
        if (local == "all") ck = compositor_kind::all;

        auto mg = parse_compositor(reader, ck, scope, anon_simple_types,
                                   anon_complex_types);
        return particle(std::make_unique<model_group>(std::move(mg)), occurs);
      }

      // Unknown element in compositor — skip
      skip_element(reader);
      return particle(element_ref{qname()}, occurs);
    }

    // The parts of a complex type that the parser collects while it reads
    // the children of an xs:complexType.  The members are references to the
    // variables of the caller.
    struct complex_type_parts {
      content_type& content;
      std::vector<attribute_use>& attributes;
      std::vector<attribute_group_ref>& attribute_group_refs;
      std::optional<wildcard>& attribute_wildcard;
      bool& mixed;
      std::optional<open_content>& oc;
      std::vector<assertion>& assertions;
    };

    bool
    is_compositor_name(const std::string& local) {
      return local == "sequence" || local == "choice" || local == "all";
    }

    compositor_kind
    compositor_kind_of(const std::string& local) {
      if (local == "choice") {
        return compositor_kind::choice;
      } else if (local == "all") {
        return compositor_kind::all;
      } else {
        return compositor_kind::sequence;
      }
    }

    derivation_method
    derivation_method_of(const std::string& local) {
      return local == "extension" ? derivation_method::extension
                                  : derivation_method::restriction;
    }

    content_kind
    element_content_kind(bool mixed) {
      return mixed ? content_kind::mixed : content_kind::element_only;
    }

    // Parse an xs:attribute, an xs:attributeGroup reference or an
    // xs:anyAttribute on which the reader is, into `parts`.  For any other
    // element the result is false, and the reader does not move.
    bool
    parse_attribute_child(xml_reader& reader, const schema_scope& scope,
                          std::vector<simple_type>& anon_simple_types,
                          const std::vector<complex_type>& anon_complex_types,
                          complex_type_parts& parts) {
      const std::string local = reader.name().local_name();
      if (local == "attribute") {
        parts.attributes.push_back(parse_attribute_use(
            reader, scope, anon_simple_types, anon_complex_types));
        return true;
      } else if (local == "attributeGroup") {
        auto ref_str = req_attr(reader, "ref");
        parts.attribute_group_refs.push_back(
            attribute_group_ref{resolve_qname(reader, ref_str)});
        skip_element(reader);
        return true;
      } else if (local == "anyAttribute") {
        parts.attribute_wildcard =
            parse_wildcard_attrs(reader, scope.target_namespace);
        skip_element(reader);
        return true;
      } else {
        return false;
      }
    }

    // The content model of an xs:group with a ref: a sequence with the
    // group reference as its only particle.  An xs:group without a ref has
    // no content model.  The reader is on the start tag.
    std::optional<model_group>
    parse_group_reference_content(xml_reader& reader) {
      std::optional<model_group> result;
      auto ref_str = opt_attr(reader, "ref");
      if (ref_str.has_value()) {
        auto ref_name = resolve_qname(reader, ref_str.value());
        auto occurs = parse_occurrence(reader);
        result.emplace(compositor_kind::sequence);
        result->add_particle(particle(group_ref{ref_name}, occurs));
      }
      skip_element(reader);
      return result;
    }

    // Parse an xs:extension or xs:restriction inside xs:simpleContent.
    void
    parse_simple_content_derivation(
        xml_reader& reader, const schema_scope& scope,
        std::vector<simple_type>& anon_simple_types,
        const std::vector<complex_type>& anon_complex_types,
        complex_type_parts& parts) {
      const auto derivation = derivation_method_of(reader.name().local_name());
      auto base_name = resolve_qname(reader, req_attr(reader, "base"));
      facet_set facets;

      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }
        if (parse_attribute_child(reader, scope, anon_simple_types,
                                  anon_complex_types, parts)) {
          // The attribute children are in `parts` already.
        } else if (reader.name().local_name() == "assert") {
          parts.assertions.push_back(
              {req_attr(reader, "test"), xpath_namespace(reader, scope)});
          skip_element(reader);
        } else {
          // Facets inside simpleContent/restriction
          parse_facet(reader, facets);
          skip_element(reader);
        }
      }

      simple_content sc;
      sc.base_type_name = base_name;
      sc.derivation = derivation;
      sc.facets = std::move(facets);
      parts.content = content_type(content_kind::simple, std::move(sc));
    }

    // Parse an xs:extension or xs:restriction inside xs:complexContent.
    void
    parse_complex_content_derivation(
        xml_reader& reader, const schema_scope& scope,
        std::vector<simple_type>& anon_simple_types,
        std::vector<complex_type>& anon_complex_types,
        complex_type_parts& parts) {
      const auto derivation = derivation_method_of(reader.name().local_name());
      auto base_name = resolve_qname(reader, req_attr(reader, "base"));

      std::optional<model_group> mg;
      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }
        const std::string local = reader.name().local_name();
        if (is_compositor_name(local)) {
          mg = parse_top_compositor(reader, compositor_kind_of(local), scope,
                                    anon_simple_types, anon_complex_types);
        } else if (local == "group") {
          // Group ref inside extension/restriction: the group's content in
          // a sequence model group.
          mg = parse_group_reference_content(reader);
        } else if (local == "openContent") {
          parts.oc = parse_open_content(reader, scope.target_namespace);
        } else if (local == "assert") {
          parts.assertions.push_back(
              {req_attr(reader, "test"), xpath_namespace(reader, scope)});
          skip_element(reader);
        } else if (!parse_attribute_child(reader, scope, anon_simple_types,
                                          anon_complex_types, parts)) {
          skip_element(reader);
        }
      }

      parts.content =
          content_type(element_content_kind(parts.mixed),
                       complex_content(base_name, derivation, std::move(mg)));
    }

    // Parse the children of xs:simpleContent or xs:complexContent.  The
    // reader is on the start tag.  `parse_derivation` reads one xs:extension
    // or xs:restriction.
    template <typename ParseDerivation>
    void
    parse_derivation_children(xml_reader& reader,
                              ParseDerivation parse_derivation) {
      std::size_t depth = reader.depth();
      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }
        parse_derivation();
      }
    }

    // Parse the body (children) of an xs:complexType
    void
    parse_complex_type_body(xml_reader& reader, const schema_scope& scope,
                            content_type& content,
                            std::vector<attribute_use>& attributes,
                            std::vector<attribute_group_ref>& attr_group_refs,
                            std::optional<wildcard>& attr_wildcard,
                            bool& is_mixed,
                            std::vector<simple_type>& anon_simple_types,
                            std::vector<complex_type>& anon_complex_types,
                            std::optional<open_content>& oc,
                            std::vector<assertion>& assertions,
                            std::optional<annotation>* out_annotation) {
      const bool apply_defaults =
          scope.default_attributes &&
          parse_boolean(
              opt_attr(reader, "defaultAttributesApply").value_or("true"));
      complex_type_parts parts{content,       attributes, attr_group_refs,
                               attr_wildcard, is_mixed,   oc,
                               assertions};
      std::size_t depth = reader.depth();

      while (read_skip_ws(reader)) {
        if (reader.node_type() == xml_node_type::end_element &&
            reader.depth() == depth) {
          break;
        }
        if (reader.node_type() != xml_node_type::start_element) continue;
        if (reader.name().namespace_uri() != namespace_uri::xsd) {
          skip_element(reader);
          continue;
        }

        const std::string local = reader.name().local_name();

        if (local == "annotation") {
          auto ann = parse_annotation(reader);
          if (ann && out_annotation) *out_annotation = std::move(*ann);
        } else if (is_compositor_name(local)) {
          auto mg =
              parse_top_compositor(reader, compositor_kind_of(local), scope,
                                   anon_simple_types, anon_complex_types);
          content = content_type(element_content_kind(is_mixed),
                                 complex_content(qname(),
                                                 derivation_method::restriction,
                                                 std::move(mg)));
        } else if (local == "group") {
          // Group ref as direct content model (shorthand for restriction
          // base="anyType" with the group's content)
          auto mg = parse_group_reference_content(reader);
          if (mg.has_value()) {
            content = content_type(
                element_content_kind(is_mixed),
                complex_content(qname(), derivation_method::restriction,
                                std::move(*mg)));
          }
        } else if (local == "simpleContent") {
          parse_derivation_children(reader, [&] {
            parse_simple_content_derivation(reader, scope, anon_simple_types,
                                            anon_complex_types, parts);
          });
        } else if (local == "complexContent") {
          if (const auto mixed = opt_attr(reader, "mixed")) {
            is_mixed = parse_boolean(*mixed);
          }
          parse_derivation_children(reader, [&] {
            parse_complex_content_derivation(reader, scope, anon_simple_types,
                                             anon_complex_types, parts);
          });
        } else if (local == "assert") {
          assertions.push_back(
              {req_attr(reader, "test"), xpath_namespace(reader, scope)});
          skip_element(reader);
        } else if (local == "openContent") {
          oc = parse_open_content(reader, scope.target_namespace);
        } else if (!parse_attribute_child(reader, scope, anon_simple_types,
                                          anon_complex_types, parts)) {
          skip_element(reader);
        }
      }
      if (apply_defaults)
        attr_group_refs.push_back(
            attribute_group_ref{*scope.default_attributes});
    }

    // A global xs:element declaration.  `typed` is true when the schema
    // gives a type (a type attribute or an anonymous type).
    struct global_element {
      element_decl declaration;
      bool typed;
    };

    // Parse a global xs:element declaration.  The reader is on the start
    // tag.
    global_element
    parse_global_element(xml_reader& reader, const schema_scope& scope,
                         std::vector<simple_type>& anon_simple_types,
                         std::vector<complex_type>& anon_complex_types) {
      // The attributes must be read before the children (the reader holds
      // the attributes of the open element only).
      auto name = req_attr(reader, "name");
      auto type_str = opt_attr(reader, "type");
      const auto block =
          controls(reader, "block", scope.declared->block_default());
      const bool nillable = bool_attr(reader, "nillable");
      const bool abstract = bool_attr(reader, "abstract");
      auto default_val = opt_attr(reader, "default");
      auto fixed_val = opt_attr(reader, "fixed");
      auto ns = bindings_of(reader, fixed_val ? fixed_val : default_val);
      const auto final =
          controls(reader, "final", scope.declared->final_default());
      std::vector<qname> other_heads;
      auto subst_str = opt_attr(reader, "substitutionGroup");
      std::optional<qname> subst_group;
      if (subst_str.has_value()) {
        std::istringstream names(*subst_str);
        for (std::string name; names >> name;) {
          auto head = resolve_qname(reader, name);
          if (subst_group)
            other_heads.push_back(std::move(head));
          else
            subst_group = std::move(head);
        }
      }
      std::optional<qname> declared_type;
      if (type_str.has_value()) {
        declared_type = resolve_qname(reader, type_str.value());
      }

      auto content =
          parse_element_content(reader, scope, name, declared_type,
                                anon_simple_types, anon_complex_types);
      auto declaration =
          element_decl(qname(scope.target_namespace, name), content.type_name,
                       nillable, abstract, default_val, fixed_val, subst_group,
                       std::move(content.alternatives));
      declaration.set_namespaces(std::move(ns));
      declaration.set_identities(std::move(content.ids));
      declaration.set_block_controls(block);
      declaration.set_final_controls(final);
      declaration.set_additional_heads(std::move(other_heads));
      if (!content.typed && subst_group) declaration.inherit_head_type();
      if (content.doc) {
        declaration.set_doc_annotation(std::move(*content.doc));
      }
      return {std::move(declaration), content.typed};
    }

  } // namespace

  schema
  schema_parser::parse(xml_reader& reader) {
    // Advance to the root xs:schema element
    if (!read_skip_ws(reader) ||
        reader.node_type() != xml_node_type::start_element ||
        !is_xs(reader.name(), "schema")) {
      throw schema_input_error(
          "schema_parser: expected <xs:schema> root element");
    }
    return parse_at_element(reader);
  }

  schema
  schema_parser::parse_at_element(xml_reader& reader) {
    schema result;

    // Read targetNamespace
    auto tns = opt_attr(reader, "targetNamespace");
    if (tns.has_value()) { result.set_target_namespace(tns.value()); }
    result.set_block_default(controls(reader, "blockDefault"));
    result.set_final_default(controls(reader, "finalDefault"));
    schema_scope scope{result.target_namespace(),
                       opt_attr(reader, "elementFormDefault") == "qualified",
                       opt_attr(reader, "attributeFormDefault") == "qualified",
                       &result};
    scope.xpath_default =
        opt_attr(reader, "xpathDefaultNamespace").value_or("");
    if (auto group = opt_attr(reader, "defaultAttributes"))
      scope.default_attributes = resolve_qname(reader, *group);
    std::string target_ns = scope.target_namespace;

    // Build namespace context from the schema element
    // Vectors for collecting anonymous types
    std::vector<simple_type> anon_simple_types;
    std::vector<complex_type> anon_complex_types;

    // The global elements.  `has_no_type[i]` is true when the schema gives
    // no type for `declared_elements[i]`.
    std::vector<element_decl> declared_elements;
    std::vector<bool> has_no_type;

    std::size_t schema_depth = reader.depth();

    while (read_skip_ws(reader)) {
      if (reader.node_type() == xml_node_type::end_element &&
          reader.depth() == schema_depth) {
        break;
      }
      if (reader.node_type() != xml_node_type::start_element) continue;
      if (reader.name().namespace_uri() != namespace_uri::xsd) {
        skip_element(reader);
        continue;
      }

      const auto& local = reader.name().local_name();

      if (local == "element") {
        auto global = parse_global_element(reader, scope, anon_simple_types,
                                           anon_complex_types);
        declared_elements.push_back(std::move(global.declaration));
        has_no_type.push_back(!global.typed);
      } else if (local == "attribute") {
        auto name = req_attr(reader, "name");
        auto type_str = opt_attr(reader, "type");
        auto default_val = opt_attr(reader, "default");
        auto fixed_val = opt_attr(reader, "fixed");
        auto ns = bindings_of(reader, fixed_val ? fixed_val : default_val);
        qname type_name;
        if (type_str.has_value()) {
          type_name = resolve_qname(reader, type_str.value());
          skip_element(reader);
        } else {
          // Bug 5: inline <xs:simpleType> child
          std::size_t attr_depth = reader.depth();
          while (read_skip_ws(reader)) {
            if (reader.node_type() == xml_node_type::end_element &&
                reader.depth() == attr_depth)
              break;
            if (reader.node_type() != xml_node_type::start_element) continue;
            if (reader.name().namespace_uri() == namespace_uri::xsd &&
                reader.name().local_name() == "simpleType") {
              std::string synth = name + "_type";
              auto st = parse_simple_type(
                  reader, scope, synth, anon_simple_types, anon_complex_types);
              type_name = register_anon_simple_type(
                  scope, std::move(st), anon_simple_types, anon_complex_types);
            } else {
              skip_element(reader);
            }
          }
        }
        auto decl = attribute_decl(qname(target_ns, name), type_name,
                                   default_val, fixed_val);
        decl.set_namespaces(std::move(ns));
        result.add_attribute(std::move(decl));
      } else if (local == "simpleType") {
        auto name = req_attr(reader, "name");
        auto st = parse_simple_type(reader, scope, name, anon_simple_types,
                                    anon_complex_types);
        result.add_simple_type(std::move(st));
      } else if (local == "complexType") {
        auto name = req_attr(reader, "name");
        bool abstract = bool_attr(reader, "abstract");
        const auto block =
            controls(reader, "block", scope.declared->block_default());
        const auto final =
            controls(reader, "final", scope.declared->final_default());
        bool mixed = bool_attr(reader, "mixed");

        content_type ct_content;
        std::vector<attribute_use> ct_attrs;
        std::vector<attribute_group_ref> ct_agrefs;
        std::optional<wildcard> ct_awild;
        std::optional<open_content> ct_oc;
        std::vector<assertion> ct_asserts;
        std::optional<annotation> ct_ann;

        parse_complex_type_body(reader, scope, ct_content, ct_attrs, ct_agrefs,
                                ct_awild, mixed, anon_simple_types,
                                anon_complex_types, ct_oc, ct_asserts, &ct_ann);

        auto ct = complex_type(qname(target_ns, name), abstract, mixed,
                               std::move(ct_content), std::move(ct_attrs),
                               std::move(ct_agrefs), std::move(ct_awild),
                               std::move(ct_oc), std::move(ct_asserts));
        ct.set_block_controls(block);
        ct.set_final_controls(final);
        if (ct_ann) ct.set_doc_annotation(std::move(*ct_ann));
        result.add_complex_type(std::move(ct));
      } else if (local == "group") {
        auto name = req_attr(reader, "name");
        // Parse the compositor child
        std::size_t grp_depth = reader.depth();
        std::optional<model_group> mg;

        while (read_skip_ws(reader)) {
          if (reader.node_type() == xml_node_type::end_element &&
              reader.depth() == grp_depth) {
            break;
          }
          if (reader.node_type() != xml_node_type::start_element) continue;
          if (reader.name().namespace_uri() != namespace_uri::xsd) {
            skip_element(reader);
            continue;
          }
          const std::string gl = reader.name().local_name();
          if (is_compositor_name(gl)) {
            mg = parse_compositor(reader, compositor_kind_of(gl), scope,
                                  anon_simple_types, anon_complex_types);
          } else {
            skip_element(reader);
          }
        }

        if (mg.has_value()) {
          result.add_model_group_def(
              model_group_def(qname(target_ns, name), std::move(mg.value())));
        }
      } else if (local == "attributeGroup") {
        auto name = req_attr(reader, "name");
        std::vector<attribute_use> attrs;
        std::vector<attribute_group_ref> agrefs;
        std::optional<wildcard> awild;

        std::size_t ag_depth = reader.depth();
        while (read_skip_ws(reader)) {
          if (reader.node_type() == xml_node_type::end_element &&
              reader.depth() == ag_depth) {
            break;
          }
          if (reader.node_type() != xml_node_type::start_element) continue;
          if (reader.name().namespace_uri() != namespace_uri::xsd) {
            skip_element(reader);
            continue;
          }
          if (reader.name().local_name() == "attribute") {
            attrs.push_back(parse_attribute_use(
                reader, scope, anon_simple_types, anon_complex_types));
          } else if (reader.name().local_name() == "attributeGroup") {
            auto ref_str = req_attr(reader, "ref");
            agrefs.push_back(
                attribute_group_ref{resolve_qname(reader, ref_str)});
            skip_element(reader);
          } else if (reader.name().local_name() == "anyAttribute") {
            awild = parse_wildcard_attrs(reader, scope.target_namespace);
            skip_element(reader);
          } else {
            skip_element(reader);
          }
        }

        result.add_attribute_group_def(
            attribute_group_def(qname(target_ns, name), std::move(attrs),
                                std::move(agrefs), std::move(awild)));
      } else if (local == "import") {
        auto ns = opt_attr(reader, "namespace").value_or("");
        auto loc = opt_attr(reader, "schemaLocation").value_or("");
        result.add_import(schema_import{ns, loc});
        skip_element(reader);
      } else if (local == "include") {
        auto loc = opt_attr(reader, "schemaLocation").value_or("");
        result.add_include(schema_include{loc});
        skip_element(reader);
      } else if (local == "defaultOpenContent") {
        auto mode_str = opt_attr(reader, "mode").value_or("interleave");
        open_content_mode mode = open_content_mode::interleave;
        if (mode_str == "suffix") mode = open_content_mode::suffix;

        const bool applies_to_empty = bool_attr(reader, "appliesToEmpty");
        result.set_default_open_content(
            open_content{mode, parse_wildcard_child(reader, target_ns)},
            applies_to_empty);
      } else {
        // Skip annotation, notation, redefine, etc.
        skip_element(reader);
      }
    }

    inherit_substitution_group_types(declared_elements, has_no_type);
    for (auto& ed : declared_elements) {
      result.add_element(std::move(ed));
    }

    // A named type that comes after an anonymous type can have the name of
    // that type.  The parser does not rename it.
    require_no_named_type_with_anonymous_name(scope, anon_simple_types,
                                              anon_complex_types);

    // Add anonymous types to the schema
    for (auto& st : anon_simple_types) {
      result.add_simple_type(std::move(st));
    }
    for (auto& ct : anon_complex_types) {
      result.add_complex_type(std::move(ct));
    }

    return result;
  }

} // namespace xb
