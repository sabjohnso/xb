// Tests for the namespace scope of ostream_writer.
//
// Laws.  For every tree of elements, attributes and namespace declarations
// that a caller can make (a declaration of a default namespace on an element
// in no namespace is the one exception: no XML text can express it, and the
// writer throws for it):
//
//   1. Names.  A reader gives back exactly the element names and the
//      attribute names (in order) that the writer received.  An element name
//      that the writer writes without a prefix is in the default namespace
//      in scope; an attribute name with a namespace always has a prefix.
//   2. Scope.  A prefix that a descendant declares for another URI hides the
//      outer binding in that descendant only.  The binding returns when the
//      descendant ends.
//   3. Caller prefixes.  The writer writes every prefix declaration of the
//      caller, and it uses the prefix of a declaration for the element that
//      carries the declaration, when the element is in that namespace.  The
//      test checks this for each element: the n-th start tag of the text
//      belongs to the n-th element in pre-order, and it holds the
//      declaration of that element and begins with that prefix.
//   4. Values.  A reader gives back the value of each attribute and the text
//      of each element exactly (the text before the first child and the text
//      after each child element), also when they hold & < > " ' newline, tab,
//      carriage return, "]]>" and a multibyte UTF-8 character.
//
// The law checks the input space: it counts each case that matters (see
// classify), reports the share of each case (RC_CLASSIFY) and asserts a least
// share for each case.  The shares are far below the rates that the generator
// gives (the rarest case is 6 to 10 percent of the trees and has a least
// share of 1 percent), so that a run does not fail by chance.  A run with
// fewer than 100 trees (a small RC_PARAMS max_success) has too few trees for
// a share to hold by chance: the test then skips the share assertions.
//
// The tests do not assert a time: a time is not stable under sanitizers and
// under parallel test runs.  The large-document tests check the output only.
// They cannot detect a slow lookup.  A guard for the cost needs a work counter
// in the production code (see the open questions).

#include <xb/expat_reader.hpp>
#include <xb/ostream_writer.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using xb::qname;

namespace {

  // What a reader finds in a document: the names of the elements in document
  // order, the names and the values of the attributes of each element, and
  // the text that follows each start tag.
  struct document_names {
    std::vector<qname> elements;
    std::vector<std::vector<qname>> attributes;
    std::vector<std::vector<std::string>> values;
    std::vector<std::string> texts;

    bool
    operator==(const document_names& other) const {
      return elements == other.elements && attributes == other.attributes &&
             values == other.values && texts == other.texts;
    }
  };

  std::vector<qname>
  attribute_names_of(const xb::expat_reader& reader) {
    std::vector<qname> attributes;
    for (std::size_t i = 0; i < reader.attribute_count(); ++i)
      attributes.push_back(reader.attribute_name(i));
    return attributes;
  }

  std::vector<std::string>
  attribute_values_of(const xb::expat_reader& reader) {
    std::vector<std::string> values;
    for (std::size_t i = 0; i < reader.attribute_count(); ++i)
      values.push_back(std::string(reader.attribute_value(i)));
    return values;
  }

  document_names
  read_names(const std::string& xml) {
    xb::expat_reader reader(xml);
    document_names names;
    std::vector<std::size_t> open; // the indexes of the open elements
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::start_element) {
        open.push_back(names.elements.size());
        names.elements.push_back(reader.name());
        names.attributes.push_back(attribute_names_of(reader));
        names.values.push_back(attribute_values_of(reader));
        names.texts.emplace_back();
      } else if (reader.node_type() == xb::xml_node_type::end_element) {
        open.pop_back();
      } else if (reader.node_type() == xb::xml_node_type::characters &&
                 !open.empty()) {
        names.texts[open.back()] += std::string(reader.text());
      }
    }
    return names;
  }

  // The start-element names of a document, in document order.
  std::vector<qname>
  element_names(const std::string& xml) {
    return read_names(xml).elements;
  }

  // -- A random element tree --------------------------------------------

  const std::string uri_a = "urn:a";
  const std::string uri_b = "urn:b";

  // The URI of the prefix xml: it needs no declaration, and it is the one
  // namespace that only an attribute can use here.
  const std::string uri_xml = "http://www.w3.org/XML/1998/namespace";

  // The namespace declaration that the caller makes on an element.  An empty
  // prefix declares the default namespace; the URI "" with the prefix ""
  // undeclares it.  A prefix can name another URI than in an ancestor.
  struct declaration {
    bool present = false;
    std::string prefix;
    std::string uri;
  };

  struct node {
    qname name;
    declaration declares;
    std::string k_value;             // the value of the attribute k
    std::vector<qname> attributes;   // after the attribute k
    std::vector<std::string> values; // the values of attributes
    std::string text;                // before the children; may be empty
    std::string tail;                // after this element, in the parent
    std::vector<node> children;
  };

  void
  declare(xb::ostream_writer& writer, const declaration& d) {
    if (d.present) writer.namespace_declaration(d.prefix, d.uri);
  }

  void
  write_tree(xb::ostream_writer& writer, const node& n) {
    writer.start_element(n.name);
    declare(writer, n.declares);
    writer.attribute(qname{"", "k"}, n.k_value);
    for (std::size_t i = 0; i < n.attributes.size(); ++i)
      writer.attribute(n.attributes[i], n.values[i]);
    if (!n.text.empty()) writer.characters(n.text);
    for (const auto& child : n.children) {
      write_tree(writer, child);
      if (!child.tail.empty()) writer.characters(child.tail);
    }
    writer.end_element();
  }

  void
  names_in_order(const node& n, document_names& out) {
    out.elements.push_back(n.name);
    std::vector<qname> attributes{qname{"", "k"}};
    attributes.insert(attributes.end(), n.attributes.begin(),
                      n.attributes.end());
    out.attributes.push_back(std::move(attributes));
    std::vector<std::string> values{n.k_value};
    values.insert(values.end(), n.values.begin(), n.values.end());
    out.values.push_back(std::move(values));
    // The text of an element: its own text, then the text after each child.
    const std::size_t index = out.texts.size();
    out.texts.push_back(n.text);
    for (const auto& child : n.children) {
      names_in_order(child, out);
      out.texts[index] += child.tail;
    }
  }

  // -- The cases that matter ---------------------------------------------

  // What the caller declared in the scope of an element.
  struct caller_scope {
    std::string default_uri;
    std::map<std::string, std::string> prefixes;
    // The URIs that had a prefix of the caller in an ancestor, whose prefix
    // a declaration of the caller has rebound to another URI since.
    std::set<std::string> shadowed;
  };

  bool
  has_prefix_for(const caller_scope& scope, const std::string& uri) {
    return std::any_of(scope.prefixes.begin(), scope.prefixes.end(),
                       [&](const auto& p) { return p.second == uri; });
  }

  caller_scope
  after(const caller_scope& outer, const declaration& d) {
    caller_scope inner = outer;
    if (d.present && d.prefix.empty()) {
      inner.default_uri = d.uri;
    } else if (d.present) {
      const auto old = outer.prefixes.find(d.prefix);
      inner.prefixes[d.prefix] = d.uri;
      if (old != outer.prefixes.end() && old->second != d.uri &&
          !has_prefix_for(inner, old->second))
        inner.shadowed.insert(old->second);
    }
    std::erase_if(inner.shadowed, [&](const std::string& uri) {
      return has_prefix_for(inner, uri);
    });
    return inner;
  }

  // Whether the writer must make a prefix for an element name: the element
  // declares another default namespace, and the caller has no prefix for it.
  bool
  element_needs_generated_prefix(const node& n, const caller_scope& inner) {
    const auto& uri = n.name.namespace_uri();
    const auto& d = n.declares;
    return d.present && d.prefix.empty() && !uri.empty() && d.uri != uri &&
           !has_prefix_for(inner, uri);
  }

  bool
  is_generated_attribute_uri(const std::string& uri,
                             const caller_scope& inner) {
    return !uri.empty() && uri != uri_xml && !has_prefix_for(inner, uri);
  }

  bool
  needs_generated_prefix(const node& n, const caller_scope& inner) {
    return element_needs_generated_prefix(n, inner) ||
           std::any_of(n.attributes.begin(), n.attributes.end(),
                       [&](const qname& attribute) {
                         return is_generated_attribute_uri(
                             attribute.namespace_uri(), inner);
                       });
  }

  // Adds the label of each case that the node and its descendants show.
  void
  classify(const node& n, const caller_scope& outer,
           std::set<std::string>& labels) {
    const auto& uri = n.name.namespace_uri();
    const auto& d = n.declares;
    const auto inner = after(outer, d);
    const bool default_decl = d.present && d.prefix.empty();

    if (needs_generated_prefix(n, inner) &&
        (inner.prefixes.count("ns1") != 0 || inner.prefixes.count("ns2") != 0))
      labels.insert(
          "generated prefix would collide with a prefix of the caller");
    for (const auto& attribute : n.attributes) {
      if (attribute.namespace_uri() == uri_xml)
        labels.insert("attribute in the xml namespace");
      if (inner.shadowed.count(attribute.namespace_uri()) != 0)
        labels.insert("attribute prefix shadowed by a rebinding");
    }

    if (default_decl && !d.uri.empty() && !uri.empty() && d.uri != uri)
      labels.insert("default declaration contradicts the element namespace");
    if (default_decl && d.uri.empty() && !uri.empty())
      labels.insert("undeclare default on a namespaced element");
    if (!uri.empty() && has_prefix_for(outer, uri))
      labels.insert("prefix of an ancestor used by a descendant");
    if (uri.empty() && !outer.default_uri.empty())
      labels.insert("no-namespace child under a default declaration");
    if (d.present && !d.prefix.empty() && outer.prefixes.count(d.prefix) != 0 &&
        outer.prefixes.at(d.prefix) != d.uri)
      labels.insert("prefix rebound to another URI");
    for (const auto& attribute : n.attributes)
      if (!attribute.namespace_uri().empty() &&
          !has_prefix_for(inner, attribute.namespace_uri()))
        labels.insert("namespaced attribute without a prefix of the caller");
    for (const auto& child : n.children)
      classify(child, inner, labels);
  }

  // The number of trees that one run of the law checks.
  constexpr std::size_t trees_per_run = 5;

  // The least number of trees for which the share assertions hold by chance.
  constexpr std::size_t min_trees_for_shares = 100;

  // Each case and the least share (in percent) of the trees that show it.
  const std::vector<std::pair<std::string, std::size_t>> case_shares = {
      {"default declaration contradicts the element namespace", 3},
      {"undeclare default on a namespaced element", 3},
      {"prefix of an ancestor used by a descendant", 3},
      {"no-namespace child under a default declaration", 3},
      {"prefix rebound to another URI", 3},
      {"namespaced attribute without a prefix of the caller", 3},
      {"generated prefix would collide with a prefix of the caller", 3},
      {"attribute in the xml namespace", 3},
      {"attribute prefix shadowed by a rebinding", 1}};

  // Counts the trees of a run and the trees that show each case.
  struct case_counter {
    std::size_t trees = 0;
    std::map<std::string, std::size_t> hits;

    void
    add(const std::set<std::string>& labels) {
      ++trees;
      for (const auto& label : labels)
        ++hits[label];
    }

    bool
    has_share(const std::string& label, std::size_t percent) const {
      const auto hit = hits.find(label);
      return hit != hits.end() && hit->second * 100 >= trees * percent;
    }
  };

  // -- Law 3: prefixes of the caller in the text -------------------------

  // The text of each start tag of a document, in document order.  The writer
  // escapes '<' and '>' in text and in values, so each '<' that is not
  // followed by '/', '?' or '!' starts a start tag, and the next '>' ends it.
  std::vector<std::string>
  start_tag_texts(const std::string& xml) {
    std::vector<std::string> tags;
    for (auto at = xml.find('<'); at != std::string::npos;
         at = xml.find('<', at + 1)) {
      const auto next = at + 1;
      const bool is_start_tag =
          next < xml.size() &&
          std::string("/?!").find(xml[next]) == std::string::npos;
      if (is_start_tag)
        tags.push_back(xml.substr(at, xml.find('>', at) - at + 1));
    }
    return tags;
  }

  // What the start tag of one element must hold.  An empty field is no
  // requirement.
  struct tag_expectation {
    std::string name_start;  // "<prefix:local", the name of the element
    std::string declaration; // xmlns:prefix="uri"
  };

  // The expectation of each element, in the pre-order of names_in_order.  An
  // element with a prefix declaration of the caller holds the declaration,
  // and it has the prefix when it is in the namespace of the declaration.
  void
  expected_tags(const node& n, std::vector<tag_expectation>& out) {
    const auto& d = n.declares;
    tag_expectation expected;
    if (d.present && !d.prefix.empty()) {
      expected.declaration = "xmlns:" + d.prefix + "=\"" + d.uri + "\"";
      if (n.name.namespace_uri() == d.uri)
        expected.name_start = "<" + d.prefix + ":" + n.name.local_name();
    }
    out.push_back(expected);
    for (const auto& child : n.children)
      expected_tags(child, out);
  }

  // Whether the tag starts with the name, and the name ends there.
  bool
  starts_with_name(const std::string& tag, const std::string& name_start) {
    const auto end = name_start.size();
    return tag.compare(0, end, name_start) == 0 && end < tag.size() &&
           (tag[end] == ' ' || tag[end] == '>' || tag[end] == '/');
  }

  bool
  tag_meets(const std::string& tag, const tag_expectation& expected) {
    return (expected.name_start.empty() ||
            starts_with_name(tag, expected.name_start)) &&
           tag.find(expected.declaration) != std::string::npos;
  }

  // -- Generators --------------------------------------------------------

  rc::Gen<qname>
  gen_name() {
    return rc::gen::map(
        rc::gen::pair(rc::gen::element(std::string(), uri_a, uri_b),
                      rc::gen::element(std::string("x"), std::string("y"))),
        [](std::pair<std::string, std::string> p) {
          return qname{p.first, p.second};
        });
  }

  rc::Gen<qname>
  gen_attribute_name() {
    return rc::gen::map(
        rc::gen::pair(rc::gen::element(std::string(), uri_a, uri_b, uri_xml),
                      rc::gen::element(std::string("x"), std::string("y"))),
        [](std::pair<std::string, std::string> p) {
          return qname{p.first, p.second};
        });
  }

  rc::Gen<declaration>
  gen_declaration(bool element_has_namespace) {
    // A default declaration on an element in no namespace is a
    // contradiction that no XML text can express.  The writer throws for
    // it (see the example test), so the law does not generate it.
    const int default_weight = element_has_namespace ? 4 : 0;
    const auto prefix_declaration = rc::gen::map(
        rc::gen::pair(rc::gen::element(std::string("a"), std::string("b"),
                                       std::string("ns1"), std::string("ns2")),
                      rc::gen::element(uri_a, uri_b)),
        [](std::pair<std::string, std::string> p) {
          return declaration{true, p.first, p.second};
        });
    return rc::gen::weightedOneOf<declaration>(
        {{6, rc::gen::just(declaration{})},
         {default_weight, rc::gen::just(declaration{true, "", uri_a})},
         {default_weight, rc::gen::just(declaration{true, "", uri_b})},
         {3, rc::gen::just(declaration{true, "", ""})},
         {12, prefix_declaration}});
  }

  // Up to two attributes with distinct names; none is named k.
  std::vector<qname>
  gen_attributes() {
    std::vector<qname> attributes;
    const auto count = *rc::gen::inRange(0, 3);
    for (int i = 0; i < count; ++i) {
      const auto name = *gen_attribute_name();
      if (std::find(attributes.begin(), attributes.end(), name) ==
          attributes.end())
        attributes.push_back(name);
    }
    return attributes;
  }

  // Zero to four pieces: plain characters and each character that XML
  // escapes or normalizes: & < > " ' newline, tab and carriage return.
  // The pieces also hold "]]>" and a multibyte UTF-8 character.
  std::string
  gen_special_string() {
    const std::vector<std::string> pieces = {
        "a",  " ",  "&",     "<",  ">",    "\"",  "'",
        "\n", "\t", "&amp;", "\r", "\r\n", "]]>", "\xC3\xA9"};
    std::string value;
    const auto count = *rc::gen::inRange(0, 5);
    for (int i = 0; i < count; ++i)
      value += *rc::gen::elementOf(pieces);
    return value;
  }

  rc::Gen<node>
  gen_node(int depth) {
    return rc::gen::exec([depth] {
      node n;
      n.name = *gen_name();
      n.declares = *gen_declaration(!n.name.namespace_uri().empty());
      n.attributes = gen_attributes();
      n.k_value = gen_special_string();
      for (std::size_t i = 0; i < n.attributes.size(); ++i)
        n.values.push_back(gen_special_string());
      n.text = gen_special_string();
      if (depth > 0) {
        const auto count = *rc::gen::inRange(1, 4);
        for (int i = 0; i < count; ++i) {
          auto child = *gen_node(depth - 1);
          child.tail = gen_special_string();
          n.children.push_back(std::move(child));
        }
      }
      return n;
    });
  }

} // namespace

// -- Examples ---------------------------------------------------------

TEST_CASE("writer namespace: an element in no namespace undeclares the "
          "default namespace",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:v", "parcel"});
  writer.namespace_declaration("", "urn:v");
  writer.start_element({"", "label"});
  writer.characters("box");
  writer.end_element();
  writer.start_element({"", "weight"});
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<parcel xmlns=\"urn:v\"><label xmlns=\"\">box</label>"
                    "<weight xmlns=\"\"/></parcel>");
  CHECK(element_names(os.str()) ==
        std::vector<qname>{{"urn:v", "parcel"}, {"", "label"}, {"", "weight"}});
}

TEST_CASE("writer namespace: an element in a namespace with no declaration "
          "declares it as the default namespace",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "a"});
  writer.start_element({"urn:u", "b"});
  writer.start_element({"urn:u", "c"});
  writer.end_element();
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<a><b xmlns=\"urn:u\"><c/></b></a>");
}

TEST_CASE("writer namespace: no declaration is added when the names already "
          "resolve",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "a"});
  writer.start_element({"", "b"});
  writer.end_element();
  writer.start_element({"urn:p", "c"});
  writer.namespace_declaration("p", "urn:p");
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<a><b/><p:c xmlns:p=\"urn:p\"/></a>");
}

TEST_CASE("writer namespace: the default namespace returns at the end of the "
          "element that changed it",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:v", "r"});
  writer.namespace_declaration("", "urn:v");
  writer.start_element({"urn:w", "inner"});
  writer.end_element();
  writer.start_element({"urn:v", "after"});
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<r xmlns=\"urn:v\"><inner xmlns=\"urn:w\"/><after/></r>");
}

TEST_CASE("writer namespace: an element whose own default declaration names "
          "another namespace gets a new prefix",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:a", "x"});
  writer.namespace_declaration("", "urn:b");
  writer.start_element({"urn:b", "y"});
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<ns1:x xmlns=\"urn:b\" xmlns:ns1=\"urn:a\"><y/></ns1:x>");
  CHECK(element_names(os.str()) ==
        std::vector<qname>{{"urn:a", "x"}, {"urn:b", "y"}});
}

TEST_CASE("writer namespace: a generated prefix does not hide a prefix of the "
          "caller",
          "[xml_writer][namespace]") {
  // The caller uses ns1 for another URI, so the generated prefix is ns2.
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:a", "x"});
  writer.namespace_declaration("", "urn:b");
  writer.namespace_declaration("ns1", "urn:c");
  writer.start_element({"urn:c", "y"});
  writer.end_element();
  writer.end_element();
  CHECK(os.str() ==
        "<ns2:x xmlns=\"urn:b\" xmlns:ns1=\"urn:c\" xmlns:ns2=\"urn:a\">"
        "<ns1:y/></ns2:x>");
  CHECK(element_names(os.str()) ==
        std::vector<qname>{{"urn:a", "x"}, {"urn:c", "y"}});
}

TEST_CASE("writer namespace: a generated prefix skips each prefix of the "
          "caller",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:a", "x"});
  writer.namespace_declaration("", "urn:b");
  writer.namespace_declaration("ns1", "urn:c");
  writer.namespace_declaration("ns2", "urn:d");
  writer.end_element();
  CHECK(os.str() ==
        "<ns3:x xmlns=\"urn:b\" xmlns:ns1=\"urn:c\" xmlns:ns2=\"urn:d\" "
        "xmlns:ns3=\"urn:a\"/>");
}

TEST_CASE("writer namespace: an element in no namespace can not declare a "
          "default namespace",
          "[xml_writer][namespace]") {
  // No XML text can say this: a name with no prefix is in the default
  // namespace, and no prefix can name "no namespace".
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "x"});
  writer.namespace_declaration("", "urn:b");
  CHECK_THROWS_AS(writer.end_element(), std::invalid_argument);
}

TEST_CASE("writer namespace: a failed tag leaves the writer unchanged",
          "[xml_writer][namespace]") {
  // The tag stays pending, so each later call fails in the same way and the
  // stream gets no text of a tag that was never written.
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "x"});
  writer.namespace_declaration("", "urn:b");

  CHECK_THROWS_AS(writer.characters("text"), std::invalid_argument);
  CHECK_THROWS_AS(writer.characters("text"), std::invalid_argument);
  CHECK_THROWS_AS(writer.start_element({"", "child"}), std::invalid_argument);
  CHECK_THROWS_AS(writer.start_element({"", "child"}), std::invalid_argument);
  CHECK_THROWS_AS(writer.end_element(), std::invalid_argument);
  CHECK_THROWS_AS(writer.end_element(), std::invalid_argument);
  CHECK(os.str().empty());
}

TEST_CASE("writer namespace: an attribute in a namespace without a prefix "
          "gets a generated prefix",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "r"});
  writer.attribute({"urn:x", "a"}, "v");
  writer.attribute({"urn:x", "b"}, "w");
  writer.end_element();
  CHECK(os.str() == "<r xmlns:ns1=\"urn:x\" ns1:a=\"v\" ns1:b=\"w\"/>");
  CHECK(read_names(os.str()).attributes ==
        std::vector<std::vector<qname>>{{{"urn:x", "a"}, {"urn:x", "b"}}});
}

TEST_CASE("writer namespace: an attribute does not use the default namespace",
          "[xml_writer][namespace]") {
  // A name with no prefix is in no namespace when it is an attribute.
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:x", "r"});
  writer.namespace_declaration("", "urn:x");
  writer.attribute({"urn:x", "a"}, "v");
  writer.end_element();
  CHECK(os.str() == "<r xmlns=\"urn:x\" xmlns:ns1=\"urn:x\" ns1:a=\"v\"/>");
  CHECK(read_names(os.str()).attributes ==
        std::vector<std::vector<qname>>{{{"urn:x", "a"}}});
}

TEST_CASE("writer namespace: an attribute uses the prefix of the caller",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "r"});
  writer.namespace_declaration("x", "urn:x");
  writer.attribute({"urn:x", "a"}, "v");
  writer.end_element();
  CHECK(os.str() == "<r xmlns:x=\"urn:x\" x:a=\"v\"/>");
}

TEST_CASE("writer namespace: the xml prefix needs no declaration",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"", "r"});
  writer.attribute({"http://www.w3.org/XML/1998/namespace", "lang"}, "en");
  writer.end_element();
  CHECK(os.str() == "<r xml:lang=\"en\"/>");
}

TEST_CASE("writer namespace: a prefix that a child binds to another URI "
          "hides the outer binding in the child only",
          "[xml_writer][namespace]") {
  std::ostringstream os;
  xb::ostream_writer writer(os);
  writer.start_element({"urn:a", "r"});
  writer.namespace_declaration("p", "urn:a");
  writer.start_element({"urn:b", "c"});
  writer.namespace_declaration("p", "urn:b");
  writer.start_element({"urn:a", "d"});
  writer.end_element();
  writer.end_element();
  writer.start_element({"urn:a", "e"});
  writer.end_element();
  writer.end_element();
  CHECK(os.str() == "<p:r xmlns:p=\"urn:a\"><p:c xmlns:p=\"urn:b\">"
                    "<d xmlns=\"urn:a\"/></p:c><p:e/></p:r>");
  CHECK(element_names(os.str()) ==
        std::vector<qname>{
            {"urn:a", "r"}, {"urn:b", "c"}, {"urn:a", "d"}, {"urn:a", "e"}});
}

// -- Cost ---------------------------------------------------------------
//
// Law: the output for n names is the closed form of n names: the scope of a
// generated prefix ends with its element, and a prefix number counts the
// prefixes in scope.  A writer that leaks a prefix, or that searches for a
// free prefix from the start each time, gives a longer or another output.
// The tests assert the output of large documents.  They do not assert a time.

namespace {

  std::string
  repeat(const std::string& item, std::size_t n) {
    std::string text;
    for (std::size_t i = 0; i < n; ++i)
      text += item;
    return text;
  }

  // The reference output of siblings_with_attribute.
  std::string
  expected_siblings(std::size_t n) {
    return "<r>" + repeat("<i xmlns:ns1=\"urn:x\" ns1:a=\"v\"/>", n) + "</r>";
  }

  // The reference output of attributes_in_many_namespaces.
  std::string
  expected_many_namespaces(std::size_t n) {
    std::string text = "<r";
    for (std::size_t i = 0; i < n; ++i)
      text += " xmlns:ns" + std::to_string(i + 1) +
              "=\"urn:" + std::to_string(i) + "\"";
    for (std::size_t i = 0; i < n; ++i)
      text += " ns" + std::to_string(i + 1) + ":a=\"v\"";
    return text + "/>";
  }

  // n sibling elements that each have the attribute {urn:x}a.
  std::string
  siblings_with_attribute(std::size_t n) {
    std::ostringstream os;
    xb::ostream_writer writer(os);
    writer.start_element({"", "r"});
    for (std::size_t i = 0; i < n; ++i) {
      writer.start_element({"", "i"});
      writer.attribute({"urn:x", "a"}, "v");
      writer.end_element();
    }
    writer.end_element();
    return os.str();
  }

  // One element with n attributes, each in another namespace.
  std::string
  attributes_in_many_namespaces(std::size_t n) {
    std::ostringstream os;
    xb::ostream_writer writer(os);
    writer.start_element({"", "r"});
    for (std::size_t i = 0; i < n; ++i)
      writer.attribute({"urn:" + std::to_string(i), "a"}, "v");
    writer.end_element();
    return os.str();
  }

} // namespace

TEST_CASE("writer namespace: sibling elements reuse a generated prefix",
          "[xml_writer][namespace][security]") {
  // The scope of a generated prefix ends with its element.
  const auto xml = siblings_with_attribute(3);
  CHECK(xml == "<r><i xmlns:ns1=\"urn:x\" ns1:a=\"v\"/>"
               "<i xmlns:ns1=\"urn:x\" ns1:a=\"v\"/>"
               "<i xmlns:ns1=\"urn:x\" ns1:a=\"v\"/></r>");
  CHECK(siblings_with_attribute(20000).find("ns2") == std::string::npos);
}

TEST_CASE("writer namespace: the output for many sibling attributes is the "
          "closed form (output only, not a cost check)",
          "[xml_writer][namespace]") {
  CHECK(siblings_with_attribute(2000) == expected_siblings(2000));
  CHECK(siblings_with_attribute(8000) == expected_siblings(8000));
}

TEST_CASE("writer namespace: the output for many attribute namespaces on one "
          "element is the closed form (output only, not a cost check)",
          "[xml_writer][namespace]") {
  const auto xml = attributes_in_many_namespaces(3);
  CHECK(xml == "<r xmlns:ns1=\"urn:0\" xmlns:ns2=\"urn:1\" "
               "xmlns:ns3=\"urn:2\" ns1:a=\"v\" ns2:a=\"v\" ns3:a=\"v\"/>");
  CHECK(attributes_in_many_namespaces(2000) == expected_many_namespaces(2000));
  CHECK(attributes_in_many_namespaces(8000) == expected_many_namespaces(8000));
}

// -- Law ----------------------------------------------------------------

TEST_CASE("writer namespace law: a reader gives back the names that the "
          "writer received",
          "[xml_writer][namespace][property]") {
  // Each run checks several trees, so that a rare case (about 6 trees of
  // 100) occurs often enough for the least share.
  case_counter counter;
  CHECK(rc::check([&] {
    const auto trees =
        *rc::gen::container<std::vector<node>>(trees_per_run, gen_node(3));
    std::set<std::string> run_labels;
    for (const auto& tree : trees) {
      std::ostringstream os;
      xb::ostream_writer writer(os);
      write_tree(writer, tree);
      document_names expected;
      names_in_order(tree, expected);
      RC_LOG() << os.str() << "\n";

      std::set<std::string> labels;
      classify(tree, caller_scope{}, labels);
      counter.add(labels);
      run_labels.insert(labels.begin(), labels.end());
      RC_ASSERT(read_names(os.str()) == expected);
    }
    for (const auto& [label, share] : case_shares)
      RC_CLASSIFY(run_labels.count(label) == 1, label);
  }));
  if (counter.trees >= min_trees_for_shares) {
    for (const auto& [label, share] : case_shares) {
      INFO("case: " << label << " in " << counter.hits[label] << " of "
                    << counter.trees << " trees");
      CHECK(counter.has_share(label, share));
    }
  } else {
    WARN("only " << counter.trees
                 << " trees: the share assertions are skipped");
  }
}

TEST_CASE("writer namespace law: the text holds the prefixes of the caller",
          "[xml_writer][namespace][property]") {
  CHECK(rc::check([] {
    const auto tree = *gen_node(3);
    std::ostringstream os;
    xb::ostream_writer writer(os);
    write_tree(writer, tree);
    const auto xml = os.str();
    RC_LOG() << xml << "\n";

    std::vector<tag_expectation> expected;
    expected_tags(tree, expected);
    const auto tags = start_tag_texts(xml);
    RC_ASSERT(xml.find("xmlns:xml=") == std::string::npos);
    RC_ASSERT(tags.size() == expected.size());
    for (std::size_t i = 0; i < tags.size(); ++i)
      RC_ASSERT(tag_meets(tags[i], expected[i]));
  }));
}
