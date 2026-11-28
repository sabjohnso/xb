#pragma once
/// @file
/// Support code for the validation tests on the integration schemas.
///
/// - tree_writer: an xml_writer that builds a small tree.  The sample
///   document generators of xb write each namespace declaration one time,
///   on the first element that uses the namespace.  A document with more
///   than one namespace is then not well-formed in the sense of
///   namespaces.  The tree writer ignores the declarations of the
///   generator.  serialize() declares the namespace of each element itself.
/// - sample_document(): one sample document for a global element.
/// - mutants_of(): documents that each have one defect.
/// - errors_of(): the errors that the validator reports for a document.
/// - loaded_schemas: a schema_set and the grammar of it, for one test file.

#include <xb/doc_generator.hpp>
#include <xb/expat_reader.hpp>
#include <xb/qname.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validator.hpp>
#include <xb/xml_writer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xb::integration {

  struct xml_node {
    qname name;
    std::vector<std::pair<qname, std::string>> attributes;
    /// Prefix declarations (prefix, uri), for the QName values in the
    /// document.
    std::vector<std::pair<std::string, std::string>> namespaces;
    std::string text;
    std::vector<xml_node> children;
  };

  /// Builds an xml_node tree from the calls of a generator.
  class tree_writer final : public xml_writer {
  public:
    void
    start_element(const qname& name) override {
      xml_node node;
      node.name = name;
      if (open_.empty()) {
        root_ = std::move(node);
        open_.push_back(&root_);
      } else {
        auto& parent = *open_.back();
        parent.children.push_back(std::move(node));
        open_.push_back(&parent.children.back());
      }
    }

    void
    end_element() override {
      open_.pop_back();
    }

    void
    attribute(const qname& name, std::string_view value) override {
      open_.back()->attributes.emplace_back(name, std::string(value));
    }

    void
    characters(std::string_view text) override {
      open_.back()->text += text;
    }

    void
    namespace_declaration(std::string_view, std::string_view) override {}

    xml_node
    take() {
      return std::move(root_);
    }

  private:
    xml_node root_;
    std::vector<xml_node*> open_;
  };

  /// Reads a document into a tree.  Text of white space only is dropped.
  /// The reader does not give the prefix declarations.  So the caller names
  /// the prefixes of the QName values, and the root declares them.
  inline xml_node
  parse_tree(
      const std::string& xml,
      const std::vector<std::pair<std::string, std::string>>& prefixes = {}) {
    expat_reader reader(xml);
    tree_writer writer;
    while (reader.read()) {
      switch (reader.node_type()) {
        case xml_node_type::start_element:
          writer.start_element(reader.name());
          for (std::size_t i = 0; i < reader.attribute_count(); ++i)
            writer.attribute(reader.attribute_name(i),
                             reader.attribute_value(i));
          break;
        case xml_node_type::end_element:
          writer.end_element();
          break;
        case xml_node_type::characters:
          if (reader.text().find_first_not_of(" \t\r\n") !=
              std::string_view::npos)
            writer.characters(reader.text());
          break;
      }
    }
    auto root = writer.take();
    root.namespaces = prefixes;
    return root;
  }

  inline std::string
  escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
      if (c == '&') {
        out += "&amp;";
      } else if (c == '<') {
        out += "&lt;";
      } else if (c == '"') {
        out += "&quot;";
      } else {
        out += c;
      }
    }
    return out;
  }

  /// The text of the document that the tree describes.  Each element that
  /// is in another namespace than its parent declares its namespace.  Each
  /// attribute in a namespace gets a prefix that its element declares.
  inline void
  serialize_into(const xml_node& node, const std::string& parent_ns,
                 std::string& out) {
    out += '<' + node.name.local_name();
    if (node.name.namespace_uri() != parent_ns) {
      out += " xmlns=\"" + escaped(node.name.namespace_uri()) + '"';
    }
    for (const auto& [prefix, uri] : node.namespaces)
      out += " xmlns:" + prefix + "=\"" + escaped(uri) + '"';
    std::size_t counter = 0;
    for (const auto& [name, value] : node.attributes) {
      if (name.namespace_uri().empty()) {
        out += ' ' + name.local_name() + "=\"" + escaped(value) + '"';
      } else {
        const std::string prefix = "a" + std::to_string(counter++);
        out += " xmlns:" + prefix + "=\"" + escaped(name.namespace_uri()) +
               "\" " + prefix + ':' + name.local_name() + "=\"" +
               escaped(value) + '"';
      }
    }
    out += '>';
    out += escaped(node.text);
    for (const auto& child : node.children)
      serialize_into(child, node.name.namespace_uri(), out);
    out += "</" + node.name.local_name() + '>';
  }

  inline std::string
  serialize(const xml_node& root) {
    std::string out;
    serialize_into(root, "\x01", out);
    return out;
  }

  inline xml_node
  sample_tree(const schema_set& schemas, const qname& element) {
    tree_writer writer;
    doc_generator(schemas).generate(element, writer);
    return writer.take();
  }

  inline std::string
  sample_document(const schema_set& schemas, const qname& element) {
    return serialize(sample_tree(schemas, element));
  }

  /// The mutations to make.  A schema can allow a thing that the default
  /// mutations add.  An example is an attribute in a foreign namespace.  An
  /// optional child can be removed without an error.
  struct mutation_options {
    bool removal = true;
    bool foreign_attribute = true;
  };

  /// A document with one defect.
  struct mutant {
    std::string label;
    std::string xml;
    /// The local name of the element or attribute that the validator must
    /// name in an error (in the path or in the message).
    std::string subject;
  };

  namespace detail {

    inline bool
    looks_typed(const std::string& text) {
      if (text.empty()) return false;
      if (text == "true" || text == "false") return true;
      return std::isdigit(static_cast<unsigned char>(text.front())) ||
             text.front() == '-';
    }

    inline xml_node*
    first_inner_node(xml_node& root) {
      for (auto& child : root.children) {
        if (!child.children.empty()) return &child;
      }
      return nullptr;
    }

    inline void
    add_undeclared_element(xml_node& parent) {
      xml_node extra;
      extra.name = qname("urn:xb:undeclared", "undeclared");
      parent.children.push_back(std::move(extra));
    }

    inline void
    add_remove_mutants(const xml_node& root, std::vector<mutant>& out) {
      if (!root.children.empty()) {
        auto copy = root;
        const auto removed = copy.children.back().name.local_name();
        copy.children.pop_back();
        out.push_back(
            {"remove the last child of the root", serialize(copy), removed});
      }
      auto copy = root;
      if (auto* inner = first_inner_node(copy)) {
        const auto removed = inner->children.front().name.local_name();
        inner->children.erase(inner->children.begin());
        out.push_back({"remove the first child of an inner element",
                       serialize(copy), removed});
      }
    }

    inline void
    add_undeclared_mutants(const xml_node& root,
                           const mutation_options& options,
                           std::vector<mutant>& out) {
      auto in_root = root;
      add_undeclared_element(in_root);
      out.push_back({"add an undeclared element to the root",
                     serialize(in_root), "undeclared"});

      auto in_inner = root;
      if (auto* inner = first_inner_node(in_inner)) {
        add_undeclared_element(*inner);
        out.push_back({"add an undeclared element to an inner element",
                       serialize(in_inner), "undeclared"});
      }

      auto attr_root = root;
      attr_root.attributes.emplace_back(qname("", "undeclaredAttribute"), "x");
      out.push_back({"add an undeclared attribute to the root",
                     serialize(attr_root), "undeclaredAttribute"});

      if (options.foreign_attribute) {
        auto attr_ns = root;
        attr_ns.attributes.emplace_back(qname("urn:xb:undeclared", "attr"),
                                        "x");
        out.push_back({"add an undeclared namespaced attribute to the root",
                       serialize(attr_ns), "attr"});
      }
    }

    inline void
    collect_nodes(xml_node& node, std::vector<xml_node*>& out) {
      out.push_back(&node);
      for (auto& child : node.children)
        collect_nodes(child, out);
    }

    // Replaces the text of the node at `node_index` (in document order), or
    // its attribute at `attribute_index` if that is not npos.
    inline mutant
    with_invalid_value(const xml_node& root, std::size_t node_index,
                       std::size_t attribute_index, const std::string& label,
                       const std::string& subject) {
      auto copy = root;
      std::vector<xml_node*> nodes;
      collect_nodes(copy, nodes);
      constexpr std::size_t npos = static_cast<std::size_t>(-1);
      if (attribute_index == npos) {
        nodes[node_index]->text = "xb invalid value";
      } else {
        nodes[node_index]->attributes[attribute_index].second =
            "xb invalid value";
      }
      return {label, serialize(copy), subject};
    }

    inline void
    add_value_mutants(const xml_node& root, std::vector<mutant>& out) {
      auto probe = root;
      std::vector<xml_node*> nodes;
      collect_nodes(probe, nodes);
      constexpr std::size_t limit = 3;
      constexpr std::size_t npos = static_cast<std::size_t>(-1);
      std::size_t made = 0;
      for (std::size_t n = 0; n < nodes.size(); ++n) {
        const auto& node = *nodes[n];
        if (made < limit && node.children.empty() && looks_typed(node.text)) {
          out.push_back(with_invalid_value(root, n, npos,
                                           "invalid value in the typed field " +
                                               node.name.local_name(),
                                           node.name.local_name()));
          ++made;
        }
        for (std::size_t a = 0; a < node.attributes.size(); ++a) {
          if (made < limit && looks_typed(node.attributes[a].second)) {
            const auto attribute = node.attributes[a].first.local_name();
            out.push_back(with_invalid_value(
                root, n, a, "invalid value in the typed attribute " + attribute,
                attribute));
            ++made;
          }
        }
      }
    }

  } // namespace detail

  /// The mutants of the sample tree.  Each has one defect.
  inline std::vector<mutant>
  mutants_of(const xml_node& root, const mutation_options& options = {}) {
    std::vector<mutant> out;
    if (options.removal) detail::add_remove_mutants(root, out);
    detail::add_undeclared_mutants(root, options, out);
    detail::add_value_mutants(root, out);
    return out;
  }

  inline std::vector<validation::validation_error>
  errors_of(const validation::grammar& grammar, const std::string& xml) {
    expat_reader reader(xml);
    validation::collect_errors errors;
    validation::validate(reader, grammar, errors);
    return errors.errors();
  }

  inline std::string
  describe(const std::vector<validation::validation_error>& errors) {
    std::string out;
    for (const auto& e : errors) {
      out += e.path + ": " + e.message + "\n";
    }
    return out;
  }

  /// True when an error has the name in its path or in its message.
  inline bool
  names_subject(const std::vector<validation::validation_error>& errors,
                const std::string& name) {
    return std::any_of(errors.begin(), errors.end(), [&](const auto& e) {
      return e.path.find(name) != std::string::npos ||
             e.message.find(name) != std::string::npos;
    });
  }

  /// The checks of one global element: the sample has no error, and each
  /// mutant of the sample has at least one error that names the changed
  /// element or attribute.
  inline void
  check_tree_and_mutants(const validation::grammar& grammar,
                         const xml_node& tree,
                         const mutation_options& options = {}) {
    const auto sample = serialize(tree);
    INFO("sample: " << sample);
    const auto sample_errors = errors_of(grammar, sample);
    INFO("errors: " << describe(sample_errors));
    CHECK(sample_errors.empty());

    const auto mutants = mutants_of(tree, options);
    CHECK(!mutants.empty());
    for (const auto& m : mutants) {
      INFO("mutant: " << m.label << "\n" << m.xml);
      const auto found = errors_of(grammar, m.xml);
      INFO("errors: " << describe(found));
      CHECK(names_subject(found, m.subject));
    }
  }

  /// A schema_set and its grammar.  A test file builds one in a function-local
  /// static, so that the schemas are read and compiled one time.
  struct loaded_schemas {
    explicit loaded_schemas(schema_set loaded)
        : schemas(std::move(loaded)),
          grammar(validation::grammar::compile(schemas)) {}

    schema_set schemas;
    validation::grammar grammar;
  };

  inline void
  check_sample_and_mutants(const validation::grammar& grammar,
                           const schema_set& schemas, const qname& element) {
    check_tree_and_mutants(grammar, sample_tree(schemas, element));
  }

} // namespace xb::integration
