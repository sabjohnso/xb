/// @file
/// Unit tests for xb::expat_reader, with particular focus on the security
/// hardening contract: external entity references and runaway entity
/// expansion are rejected by default, while internal general entities
/// continue to work for documents that legitimately use them.

#include <xb/expat_reader.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

  // -- A random tree of namespace declarations ---------------------------
  //
  // Except for xml, which is always bound, namespace_uri_for_prefix(p) at an
  // event of an element E is the URI of the nearest declaration of p on E or on
  // an ancestor of E, and "" when no such declaration exists. scope_reference()
  // states the law in the simplest way: it scans the whole chain of ancestors.

  // Slot 0 is the default namespace; slots 1 and 2 are the prefixes "p" and
  // "q".  The value "-" means that the element does not declare the slot.
  struct scope_node {
    std::vector<std::string> slots;
    // Markup of the text of the element and of the value of each attribute
    // k0, k1, ...  The markup has entities and multibyte UTF-8 characters.
    // The text is not empty.
    std::string text;
    std::vector<std::string> attribute_values;
    std::vector<scope_node> children;
  };

  const std::vector<std::string> slot_prefixes = {"", "p", "q"};

  std::string
  scope_reference(const std::vector<const scope_node*>& chain,
                  std::size_t slot) {
    std::string found;
    for (const auto* node : chain)
      if (node->slots[slot] != "-") found = node->slots[slot];
    return found;
  }

  void
  scope_emit(const scope_node& node, std::string& out) {
    out += "<e";
    for (std::size_t slot = 0; slot < slot_prefixes.size(); ++slot) {
      if (node.slots[slot] != "-") {
        out += slot == 0 ? " xmlns" : " xmlns:" + slot_prefixes[slot];
        out += "=\"" + node.slots[slot] + "\"";
      }
    }
    for (std::size_t i = 0; i < node.attribute_values.size(); ++i)
      out += " k" + std::to_string(i) + "=\"" + node.attribute_values[i] + "\"";
    out += ">" + node.text;
    for (const auto& child : node.children)
      scope_emit(child, out);
    out += "</e>";
  }

  using scope_chain = std::vector<const scope_node*>;

  // The chain of each reader event of the tree: start, text and end.
  void
  scope_chains(const scope_node& node, scope_chain chain,
               std::vector<scope_chain>& out) {
    chain.push_back(&node);
    out.push_back(chain);
    out.push_back(chain);
    for (const auto& child : node.children)
      scope_chains(child, chain, out);
    out.push_back(chain);
  }

  // Markup of one to eight pieces: plain text, entities, and characters of
  // two, three and four bytes in UTF-8.
  std::string
  gen_markup() {
    const std::vector<std::string> pieces = {
        "t",      "x y",      "&amp;",        "&lt;",
        "&#233;", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80"};
    std::string markup;
    const auto count = *rc::gen::inRange(1, 9);
    for (int i = 0; i < count; ++i)
      markup += *rc::gen::elementOf(pieces);
    return markup;
  }

  rc::Gen<scope_node>
  gen_scope_node(int depth) {
    return rc::gen::exec([depth] {
      scope_node node;
      const auto pick = [](std::vector<std::string> values) {
        return *rc::gen::elementOf(values);
      };
      node.slots = {pick({"-", "-", "urn:1", "urn:2", ""}),
                    pick({"-", "-", "urn:1", "urn:2"}),
                    pick({"-", "-", "urn:1", "urn:2"})};
      node.text = gen_markup();
      const auto attribute_count = *rc::gen::inRange(0, 3);
      for (int i = 0; i < attribute_count; ++i)
        node.attribute_values.push_back(gen_markup());
      if (depth > 0) {
        const auto count = *rc::gen::inRange(0, 4);
        for (int i = 0; i < count; ++i)
          node.children.push_back(*gen_scope_node(depth - 1));
      }
      return node;
    });
  }

  std::string
  nested_document(std::size_t levels) {
    std::string xml;
    for (std::size_t i = 0; i < levels; ++i)
      xml += "<e>";
    for (std::size_t i = 0; i < levels; ++i)
      xml += "</e>";
    return xml;
  }

  // The attributes of the current event, as "name=value" items.
  std::string
  attribute_listing(const xb::expat_reader& reader) {
    std::string listing;
    for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
      listing += "{" + reader.attribute_name(i).namespace_uri() + "}" +
                 reader.attribute_name(i).local_name() + "=" +
                 std::string(reader.attribute_value(i)) + " ";
    }
    return listing;
  }

  // The URI of each prefix that the tests declare, as "prefix=uri" items.
  std::string
  prefix_listing(const xb::expat_reader& reader) {
    std::string listing;
    for (const auto& prefix : slot_prefixes) {
      listing += prefix + "=" +
                 std::string(reader.namespace_uri_for_prefix(prefix)) + " ";
    }
    return listing;
  }

  // Everything that the reader tells about each event of a document: type,
  // name with namespace, text, attributes, prefixes in scope and position.
  std::string
  event_listing(xb::expat_reader& reader) {
    std::string listing;
    while (reader.read()) {
      listing += std::to_string(static_cast<int>(reader.node_type())) + ":{" +
                 reader.name().namespace_uri() + "}" +
                 reader.name().local_name() + ":" + std::string(reader.text()) +
                 ":" + attribute_listing(reader) + ":" +
                 prefix_listing(reader) + ":" + std::to_string(reader.line()) +
                 ":" + std::to_string(reader.column()) + "\n";
    }
    return listing;
  }

  std::string
  collect_text(xb::xml_reader& reader) {
    std::string text;
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::characters) {
        text += std::string(reader.text());
      }
    }
    return text;
  }

} // namespace

// ---------------------------------------------------------------------------
// Baseline behaviour
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader parses a minimal document", "[expat_reader]") {
  xb::expat_reader r("<r>hello</r>");
  CHECK(collect_text(r) == "hello");
}

TEST_CASE("expat_reader expands internal general entities", "[expat_reader]") {
  // Internal general entities are a legitimate XML 1.0 feature used by
  // standards documents (UBL xmldsig, W3C XMLSchema). The hardening must
  // not break them.
  std::string xml = "<?xml version=\"1.0\"?>"
                    "<!DOCTYPE r [<!ENTITY foo \"bar\">]>"
                    "<r>&foo;</r>";
  xb::expat_reader r(xml);
  CHECK(collect_text(r) == "bar");
}

// ---------------------------------------------------------------------------
// Security: external entity references (XXE)
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader rejects external entity references by default",
          "[expat_reader][security][XXE]") {
  // The referenced URI does not need to exist — the rejection happens
  // before any I/O is attempted, so this test does not depend on the
  // filesystem.
  std::string xml =
      "<?xml version=\"1.0\"?>"
      "<!DOCTYPE r [<!ENTITY x SYSTEM \"file:///nonexistent/path\">]>"
      "<r>&x;</r>";
  REQUIRE_THROWS_AS(xb::expat_reader(xml), std::runtime_error);
}

TEST_CASE(
    "expat_reader accepts external entity references when explicitly opted in",
    "[expat_reader][security][XXE]") {
  std::string xml =
      "<?xml version=\"1.0\"?>"
      "<!DOCTYPE r [<!ENTITY x SYSTEM \"file:///nonexistent/path\">]>"
      "<r>&x;</r>";
  xb::expat_reader_options opts;
  opts.allow_external_entities = true;
  // With opt-in, no rejection handler is installed; expat's default
  // behaviour is to skip the reference (treat it as unexpanded). The
  // parse must not throw.
  REQUIRE_NOTHROW(xb::expat_reader(xml, opts));
}

// ---------------------------------------------------------------------------
// Security: billion-laughs / entity-expansion amplification
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader rejects billion-laughs amplification by default",
          "[expat_reader][security][DoS]") {
  // 11 levels of 4-fan-out gives ~3 MiB of expanded text from ~600 bytes
  // of input, an amplification factor of ~5000x — well over the
  // configured maximum. The activation threshold (set to 1 MiB by the
  // hardening) is also exceeded, so expat aborts.
  std::string xml = "<?xml version=\"1.0\"?>"
                    "<!DOCTYPE lolz ["
                    "<!ENTITY l0 \"lol\">"
                    "<!ENTITY l1 \"&l0;&l0;&l0;&l0;\">"
                    "<!ENTITY l2 \"&l1;&l1;&l1;&l1;\">"
                    "<!ENTITY l3 \"&l2;&l2;&l2;&l2;\">"
                    "<!ENTITY l4 \"&l3;&l3;&l3;&l3;\">"
                    "<!ENTITY l5 \"&l4;&l4;&l4;&l4;\">"
                    "<!ENTITY l6 \"&l5;&l5;&l5;&l5;\">"
                    "<!ENTITY l7 \"&l6;&l6;&l6;&l6;\">"
                    "<!ENTITY l8 \"&l7;&l7;&l7;&l7;\">"
                    "<!ENTITY l9 \"&l8;&l8;&l8;&l8;\">"
                    "<!ENTITY l10 \"&l9;&l9;&l9;&l9;\">"
                    "]>"
                    "<lolz>&l10;</lolz>";
  REQUIRE_THROWS_AS(xb::expat_reader(xml), std::runtime_error);
}

TEST_CASE("expat_reader allows modest entity expansion under the limit",
          "[expat_reader][security]") {
  // Tiny amplification well under the 100x cap and well under the 1 MiB
  // activation threshold — must succeed.
  std::string xml = "<?xml version=\"1.0\"?>"
                    "<!DOCTYPE r ["
                    "<!ENTITY a \"AAAA\">"
                    "<!ENTITY b \"&a;&a;&a;&a;\">"
                    "]>"
                    "<r>&b;</r>";
  xb::expat_reader r(xml);
  CHECK(collect_text(r) == "AAAAAAAAAAAAAAAA");
}

// ---------------------------------------------------------------------------
// Security: parameter entity parsing is disabled by default
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader does not parse parameter entities by default",
          "[expat_reader][security]") {
  // A parameter entity referencing an external URL would, if parsed,
  // attempt to fetch the URL. With XML_PARAM_ENTITY_PARSING_NEVER the
  // declaration is skipped entirely and parsing succeeds without any
  // I/O attempt.
  std::string xml = "<?xml version=\"1.0\"?>"
                    "<!DOCTYPE r ["
                    "<!ENTITY % unused SYSTEM \"file:///nonexistent\">"
                    "]>"
                    "<r>ok</r>";
  xb::expat_reader r(xml);
  CHECK(collect_text(r) == "ok");
}

// ---------------------------------------------------------------------------
// Namespace scope
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader looks up a prefix in the ancestors only",
          "[expat_reader][namespace]") {
  xb::expat_reader r(
      "<r><a xmlns:p=\"urn:p\"><b/></a><c xmlns:p=\"urn:q\"/><e>t</e></r>");
  std::string inside;
  std::string after;
  while (r.read()) {
    const bool is_text = r.node_type() == xb::xml_node_type::characters;
    if (r.node_type() == xb::xml_node_type::start_element &&
        r.name().local_name() == "b") {
      inside = std::string(r.namespace_uri_for_prefix("p"));
    } else if (is_text) {
      after = std::string(r.namespace_uri_for_prefix("p"));
    }
  }
  CHECK(inside == "urn:p");
  CHECK(after.empty());
}

// Namespaces in XML 1.0 §3, Reserved Prefixes and Namespace Names.
TEST_CASE("expat_reader binds xml throughout the document",
          "[expat_reader][namespace]") {
  std::string document;
  SECTION("implicit binding") {
    document = R"(<r><a xml:lang="en">text</a><b/></r>)";
  }
  SECTION("explicit binding") {
    document =
        R"(<r><a xmlns:xml="http://www.w3.org/XML/1998/namespace">text</a><b/></r>)";
  }
  xb::expat_reader reader(document);
  std::size_t events = 0;
  while (reader.read()) {
    CHECK(reader.namespace_uri_for_prefix("xml") ==
          "http://www.w3.org/XML/1998/namespace");
    ++events;
  }
  CHECK(events == 7);
}

TEST_CASE("expat_reader rejects rebinding xml", "[expat_reader][namespace]") {
  REQUIRE_THROWS_AS(xb::expat_reader(R"(<r xmlns:xml="urn:other"/>)"),
                    std::runtime_error);
  REQUIRE_THROWS_AS(xb::expat_reader(R"(<r><a xmlns:xml="urn:other"/></r>)"),
                    std::runtime_error);
}

// The cases of the namespace law (see scope_cases) and the least share of the
// generated trees in which each case must occur.  The shares are far below
// the rates that the generator gives, so that a run does not fail by chance.
namespace {

  const std::vector<std::pair<std::string, std::size_t>> scope_case_shares = {
      {"prefix rebound in a descendant", 5},
      {"default undeclared under a default", 5},
      {"binding restored after a sibling", 5}};

  // Whether node or a descendant declares slot with another URI than value.
  bool
  declares_other(const scope_node& node, std::size_t slot,
                 const std::string& value) {
    return (node.slots[slot] != "-" && node.slots[slot] != value) ||
           std::any_of(node.children.begin(), node.children.end(),
                       [&](const scope_node& child) {
                         return declares_other(child, slot, value);
                       });
  }

  // A later sibling of an element that declares another URI for a slot sees
  // the URI of the parent again.
  bool
  restored_after_sibling(const scope_node& parent, const scope_chain& chain) {
    bool found = false;
    for (std::size_t slot = 0; slot < slot_prefixes.size(); ++slot) {
      const auto value = scope_reference(chain, slot);
      for (std::size_t i = 0; i + 1 < parent.children.size(); ++i)
        found = found || declares_other(parent.children[i], slot, value);
    }
    return found;
  }

  // Adds the label of each case that the node and its descendants show.
  // outer holds the ancestors of the node.
  void
  scope_cases(const scope_node& node, scope_chain outer,
              std::set<std::string>& cases) {
    for (std::size_t slot = 0; slot < slot_prefixes.size(); ++slot) {
      const auto before = scope_reference(outer, slot);
      const auto& declared = node.slots[slot];
      if (slot > 0 && declared != "-" && !before.empty() && before != declared)
        cases.insert("prefix rebound in a descendant");
      if (slot == 0 && declared.empty() && !before.empty())
        cases.insert("default undeclared under a default");
    }
    outer.push_back(&node);
    if (restored_after_sibling(node, outer))
      cases.insert("binding restored after a sibling");
    for (const auto& child : node.children)
      scope_cases(child, outer, cases);
  }

  // "zz" is never declared. "xml" is bound even without a declaration.
  const std::vector<std::string> lookup_prefixes = {"", "p", "q", "zz", "xml"};

  // The URI that the scan of the chain gives for a prefix.
  std::string
  reference_uri(const scope_chain& chain, const std::string& prefix) {
    if (prefix == "xml") return "http://www.w3.org/XML/1998/namespace";
    const auto slot =
        std::find(slot_prefixes.begin(), slot_prefixes.end(), prefix);
    if (slot != slot_prefixes.end()) {
      return scope_reference(
          chain, static_cast<std::size_t>(slot - slot_prefixes.begin()));
    } else {
      return std::string();
    }
  }

  // Counts the trees of a run and the trees that show each case.
  struct case_counter {
    std::size_t trees = 0;
    std::map<std::string, std::size_t> hits;

    void
    add(const std::set<std::string>& cases) {
      ++trees;
      for (const auto& label : cases)
        ++hits[label];
    }

    bool
    has_share(const std::string& label, std::size_t percent) const {
      const auto hit = hits.find(label);
      return hit != hits.end() && hit->second * 100 >= trees * percent;
    }
  };

} // namespace

TEST_CASE("expat_reader namespace law: a lookup equals the scan of the "
          "ancestor chain",
          "[expat_reader][namespace][property]") {
  case_counter counter;
  CHECK(rc::check([&] {
    const auto tree = *gen_scope_node(4);
    std::string xml;
    scope_emit(tree, xml);
    std::vector<scope_chain> chains;
    scope_chains(tree, {}, chains);

    std::set<std::string> cases;
    scope_cases(tree, {}, cases);
    counter.add(cases);
    for (const auto& [label, share] : scope_case_shares)
      RC_CLASSIFY(cases.count(label) == 1, label);

    xb::expat_reader reader(xml);
    std::size_t event = 0;
    while (reader.read()) {
      RC_ASSERT(event < chains.size());
      for (const auto& prefix : lookup_prefixes) {
        RC_ASSERT(std::string(reader.namespace_uri_for_prefix(prefix)) ==
                  reference_uri(chains[event], prefix));
      }
      ++event;
    }
    RC_ASSERT(event == chains.size());
  }));
  // A run with fewer trees than this (a small RC_PARAMS max_success) has too
  // few trees for a share to hold by chance.
  constexpr std::size_t min_trees_for_shares = 100;
  if (counter.trees >= min_trees_for_shares) {
    for (const auto& [label, share] : scope_case_shares) {
      INFO("case: " << label << " in " << counter.hits[label] << " of "
                    << counter.trees << " trees");
      CHECK(counter.has_share(label, share));
    }
  } else {
    WARN("only " << counter.trees
                 << " trees: the share assertions are skipped");
  }
}

TEST_CASE("expat_reader output: a prefix of the root is found at many siblings",
          "[expat_reader][namespace]") {
  // This test checks the output only.  It cannot detect a slow lookup: a
  // unit test must not assert a time, and no work counter exists yet.
  const std::size_t siblings = 50000;
  std::string xml = "<r xmlns:xs=\"urn:xs\" xmlns:xsi=\"urn:xsi\">";
  for (std::size_t i = 0; i < siblings; ++i)
    xml += "<i xsi:type=\"xs:string\"/>";
  xml += "</r>";

  xb::expat_reader reader(xml);
  std::size_t resolved = 0;
  while (reader.read()) {
    if (reader.node_type() == xb::xml_node_type::start_element &&
        reader.namespace_uri_for_prefix("xs") == "urn:xs")
      ++resolved;
  }

  CHECK(resolved == siblings + 1);
}

// Law: a lookup of a declared prefix gives its URI, whatever the number of
// declarations in scope.  The documents below have many declarations: the
// lookups are checked by their outputs only.  These tests cannot detect a
// slow lookup.
namespace {

  // n nested elements that each declare one prefix, and n empty leaves.
  std::string
  nested_declarations(std::size_t n) {
    std::string xml;
    for (std::size_t i = 0; i < n; ++i)
      xml += "<a xmlns:p" + std::to_string(i) + "=\"urn:" + std::to_string(i) +
             "\">";
    for (std::size_t i = 0; i < n; ++i)
      xml += "<i/>";
    for (std::size_t i = 0; i < n; ++i)
      xml += "</a>";
    return xml;
  }

  // One root with n declarations (the prefix p0 is the last) and n leaves.
  std::string
  wide_declarations(std::size_t n) {
    std::string xml = "<r";
    for (std::size_t i = n; i > 0; --i)
      xml += " xmlns:p" + std::to_string(i - 1) +
             "=\"urn:" + std::to_string(i - 1) + "\"";
    xml += ">";
    for (std::size_t i = 0; i < n; ++i)
      xml += "<i/>";
    xml += "</r>";
    return xml;
  }

  // The number of start events at which the prefix p0 is bound to "urn:0".
  std::size_t
  count_p0(const std::string& xml) {
    xb::expat_reader reader(xml);
    std::size_t resolved = 0;
    while (reader.read()) {
      if (reader.node_type() == xb::xml_node_type::start_element &&
          reader.namespace_uri_for_prefix("p0") == "urn:0")
        ++resolved;
    }
    return resolved;
  }

} // namespace

TEST_CASE("expat_reader output: lookups with many declaring ancestors",
          "[expat_reader][namespace]") {
  // n declarations on nested elements and n leaves: each of the 2n start
  // events sees p0.
  CHECK(count_p0(nested_declarations(50)) == 100);
  CHECK(count_p0(nested_declarations(2000)) == 4000);
}

TEST_CASE("expat_reader output: lookups with many declarations on one element",
          "[expat_reader][namespace]") {
  // The root and n leaves see p0.
  CHECK(count_p0(wide_declarations(50)) == 51);
  CHECK(count_p0(wide_declarations(4000)) == 4001);
}

// ---------------------------------------------------------------------------
// Nesting depth limit
// ---------------------------------------------------------------------------

TEST_CASE("expat_reader accepts nesting up to max_depth",
          "[expat_reader][security]") {
  xb::expat_reader_options options;
  options.max_depth = 20;
  CHECK_NOTHROW(xb::expat_reader(nested_document(20), options));
}

TEST_CASE("expat_reader rejects nesting deeper than max_depth",
          "[expat_reader][security]") {
  xb::expat_reader_options options;
  options.max_depth = 20;
  CHECK_THROWS_WITH(xb::expat_reader(nested_document(21), options),
                    Catch::Matchers::ContainsSubstring("nesting"));
}

TEST_CASE("expat_reader accepts a document of 5000 levels by default",
          "[expat_reader][security]") {
  CHECK_NOTHROW(xb::expat_reader(nested_document(5000)));
}

TEST_CASE("expat_reader rejects a document of 20000 levels by default",
          "[expat_reader][security]") {
  CHECK_THROWS_AS(xb::expat_reader(nested_document(20000)), std::runtime_error);
}

// ---------------------------------------------------------------------------
// Parse in chunks (a document of 4 GiB or more does not fit in one call)
// ---------------------------------------------------------------------------

// Law (chunk law): for a well-formed document and each chunk size from 1 to
// 40 bytes, the events of the chunked parse (type, name, text, attributes,
// prefixes in scope, line and column) are the events of the parse of the
// whole document.  The documents have text after child elements, CDATA
// sections, comments, processing instructions, CR and CRLF line ends,
// whitespace-only text, entities and multibyte characters, so that the chunk
// boundaries fall inside each of these constructs.  The reference is the parse
// of the whole document.
namespace {

  // Text of one to six pieces.  The pieces have plain text, whitespace,
  // line ends (LF, CR and CRLF), entities and multibyte UTF-8 characters.
  std::string
  gen_chunk_text() {
    const std::vector<std::string> pieces = {"t",
                                             " ",
                                             "\n",
                                             "\r",
                                             "\r\n",
                                             "\t \n",
                                             "&amp;",
                                             "&#233;",
                                             "\xC3\xA9",
                                             "\xE2\x82\xAC",
                                             "\xF0\x9F\x98\x80"};
    std::string text;
    const auto count = *rc::gen::inRange(1, 7);
    for (int i = 0; i < count; ++i)
      text += *rc::gen::elementOf(pieces);
    return text;
  }

  // The content of a CDATA section: no "]]>" and markup characters that stay
  // text.
  std::string
  gen_cdata_body() {
    const std::vector<std::string> pieces = {
        "t", "<", "&", "]", "]]", "\r\n", "\n", "<a>", "\xC3\xA9"};
    std::string body;
    const auto count = *rc::gen::inRange(0, 5);
    for (int i = 0; i < count; ++i)
      body += *rc::gen::elementOf(pieces);
    // The pieces have no ">" after "]": the body never has "]]>".  The final
    // letter keeps the body from ending with "]".
    return body + "z";
  }

  // A comment, a processing instruction, a CDATA section or text.
  std::string
  gen_chunk_leaf() {
    switch (*rc::gen::inRange(0, 5)) {
      case 0:
        return gen_chunk_text();
      case 1:
        return "<![CDATA[" + gen_cdata_body() + "]]>";
      case 2:
        return "<!--" +
               *rc::gen::elementOf(
                   std::vector<std::string>{" c ", "- a", "a-b", "\r\n", ""}) +
               "-->";
      case 3:
        return *rc::gen::elementOf(
            std::vector<std::string>{" ", "\r\n", "\n\t", "\r", "  \r\n "});
      default:
        return "<?pi " +
               *rc::gen::elementOf(
                   std::vector<std::string>{"d", "", "x y", "\r\n"}) +
               "?>";
    }
  }

  // The content of an element: leaves, and child elements that have text
  // after them.
  std::string
  gen_chunk_content(int depth) {
    std::string content;
    const auto count = *rc::gen::inRange(1, 7);
    for (int i = 0; i < count; ++i) {
      if (depth > 0 && *rc::gen::inRange(0, 2) == 0) {
        content += "<c k=\"" + gen_chunk_text() + "\"\r\n  m='v'>" +
                   gen_chunk_content(depth - 1) + "</c>";
      } else {
        content += gen_chunk_leaf();
      }
    }
    return content;
  }

  std::string
  gen_chunk_document() {
    const std::vector<std::string> prologs = {"", "<?xml version=\"1.0\"?>\r\n",
                                              "<!-- c -->\n"};
    return *rc::gen::elementOf(prologs) + "<r xmlns:p=\"urn:p\">" +
           gen_chunk_content(3) + "</r>\r\n";
  }

  bool
  contains(const std::string& xml, const std::string& part) {
    return xml.find(part) != std::string::npos;
  }

  // The part of the document inside the root element (the end line of the
  // document is not part of it).
  std::string
  root_content(const std::string& xml) {
    return xml.substr(0, xml.rfind("</r>"));
  }

  // True when something other than the end of a child or of the root follows
  // the end tag of a child.
  bool
  has_tail_after_child(const std::string& xml) {
    bool found = false;
    for (auto at = xml.find("</c>"); at != std::string::npos;
         at = xml.find("</c>", at + 1)) {
      const auto next = xml.substr(at + 4, 4);
      found = found || !(next == "</c>" || next == "</r>");
    }
    return found;
  }

  // True when a tag ends and one or more white space characters come before
  // the next "<".
  bool
  has_whitespace_only_text(const std::string& xml) {
    bool found = false;
    for (auto at = xml.find('>'); at != std::string::npos;
         at = xml.find('>', at + 1)) {
      const auto end = xml.find_first_not_of(" \t\r\n", at + 1);
      found = found ||
              (end != at + 1 && end != std::string::npos && xml[end] == '<');
    }
    return found;
  }

} // namespace

TEST_CASE("expat_reader chunk law: the chunk size does not change the events",
          "[expat_reader][property]") {
  CHECK(rc::check([] {
    const std::string xml = gen_chunk_document();
    const auto chunk = static_cast<std::size_t>(*rc::gen::inRange(1, 41));
    RC_CLASSIFY(contains(xml, "<![CDATA["), "cdata");
    RC_CLASSIFY(contains(xml, "<!--"), "comment");
    RC_CLASSIFY(contains(xml, "<?pi"), "processing instruction");
    RC_CLASSIFY(contains(root_content(xml), "\r\n"), "crlf");
    RC_CLASSIFY(has_tail_after_child(xml), "tail after a child");
    RC_CLASSIFY(has_whitespace_only_text(xml), "whitespace-only text");

    xb::expat_reader whole(xml);
    xb::expat_reader_options options;
    options.parse_chunk_size = chunk;
    xb::expat_reader chunked(xml, options);
    RC_ASSERT(event_listing(whole) == event_listing(chunked));
  }));
}

TEST_CASE("expat_reader accepts a chunk size that is larger than INT_MAX",
          "[expat_reader]") {
  // The value must not overflow the int of expat or make the reader throw.
  const std::string xml = "<r xmlns:p=\"urn:p\" a=\"&amp;\">t&amp;\xC3\xA9</r>";
  xb::expat_reader whole(xml);
  const auto expected = event_listing(whole);
  const std::vector<std::size_t> sizes = {
      static_cast<std::size_t>(std::numeric_limits<int>::max()) + 1,
      std::numeric_limits<std::size_t>::max()};
  for (const auto size : sizes) {
    xb::expat_reader_options options;
    options.parse_chunk_size = size;
    xb::expat_reader chunked(xml, options);
    CHECK(event_listing(chunked) == expected);
  }
}

TEST_CASE("expat_reader reports an error in a later chunk", "[expat_reader]") {
  xb::expat_reader_options options;
  options.parse_chunk_size = 4;
  CHECK_THROWS_AS(xb::expat_reader("<r>text</s>", options), std::runtime_error);
  CHECK_THROWS_AS(xb::expat_reader("<r>text", options), std::runtime_error);
}

TEST_CASE("expat_reader rejects an empty document with a chunk size",
          "[expat_reader]") {
  xb::expat_reader_options options;
  options.parse_chunk_size = 4;
  CHECK_THROWS_AS(xb::expat_reader("", options), std::runtime_error);
}

TEST_CASE("expat_reader rejects a chunk size of zero", "[expat_reader]") {
  xb::expat_reader_options options;
  options.parse_chunk_size = 0;
  CHECK_THROWS_AS(xb::expat_reader("<r/>", options), std::invalid_argument);
}

TEST_CASE("parse_budget checks additions without wrapping or sharing counters",
          "[expat_reader][security]") {
  constexpr auto maximum = std::numeric_limits<std::size_t>::max();
  xb::parse_limits limits;
  limits.max_retained_bytes = maximum;
  limits.max_text_bytes = maximum;
  limits.max_events = 1;
  xb::parse_budget first(limits);
  CHECK(first.retain(maximum - 1));
  CHECK_FALSE(first.retain(2));
  CHECK(first.exceeded() == xb::parse_limit::retained_bytes);
  CHECK_FALSE(first.event());
  xb::parse_budget second(limits);
  CHECK(second.event());
  CHECK(second.text(maximum));
  CHECK_FALSE(second.text(1));
  CHECK(second.exceeded() == xb::parse_limit::text_bytes);
  xb::parse_budget third(limits);
  CHECK(third.event());
  CHECK_FALSE(third.event());
  CHECK(third.exceeded() == xb::parse_limit::events);
}

TEST_CASE(
    "expat_reader budgets count retained events and UTF-8 bytes across chunks",
    "[expat_reader][security]") {
  using options = xb::expat_reader_options;
  using limit = xb::parse_limit;
  const auto boundary = [](const std::string& xml, std::size_t options::* field,
                           std::size_t exact, limit expected) {
    xb::expat_reader reference(xml);
    const auto listing = event_listing(reference);
    for (const std::size_t chunk : {1u, 2u, 7u, 1024u}) {
      CAPTURE(xml, chunk, exact);
      options opts;
      opts.parse_chunk_size = chunk;
      opts.*field = exact;
      xb::expat_reader reader(xml, opts);
      CHECK(event_listing(reader) == listing);
      opts.*field = exact - 1;
      try {
        xb::expat_reader excess(xml, opts);
        FAIL("accepted a document over budget");
      } catch (const xb::parse_limit_error& error) {
        CHECK(error.limit == expected);
      }
    }
  };

  boundary("<r/>", &options::max_input_bytes, 4, limit::input_bytes);
  boundary(nested_document(20), &options::max_depth, 20, limit::depth);
  std::string siblings = "<r>";
  for (int i = 0; i < 100; ++i)
    siblings += "<a/>";
  boundary(siblings + "</r>", &options::max_events, 202, limit::events);
  const std::string text = "<r>a&amp;é<![CDATA[b]]><c/>xy</r>";
  boundary(text, &options::max_events, 6, limit::events);
  boundary(text, &options::max_text_bytes, 7, limit::text_bytes);
  boundary(text, &options::max_retained_bytes, 11, limit::retained_bytes);
  boundary("<" + std::string(128, 'n') + "/>", &options::max_retained_bytes,
           256, limit::retained_bytes);
  boundary("<r attr='abc' b='&amp;'/>", &options::max_retained_bytes, 11,
           limit::retained_bytes);
  // Declaration p + urn:x, two expanded element names, attribute name and
  // value.
  boundary("<p:r xmlns:p='urn:x' p:k='v'/>", &options::max_retained_bytes, 25,
           limit::retained_bytes);
}

TEST_CASE("expat_reader reports input limits before XML syntax errors",
          "[expat_reader][security]") {
  xb::expat_reader_options opts;
  opts.max_input_bytes = 0;
  CHECK_THROWS_AS(xb::expat_reader("!", opts), xb::parse_limit_error);
  opts.max_input_bytes = 1;
  try {
    xb::expat_reader malformed("!", opts);
    FAIL("accepted malformed XML");
  } catch (const xb::parse_limit_error&) {
    FAIL("reported a limit for malformed XML");
  } catch (const xb::schema_input_error&) { SUCCEED(); }
}

TEST_CASE("expat_reader reports the first exhausted allowance across chunks",
          "[expat_reader][security]") {
  for (const auto chunk : {1u, 1024u}) {
    CAPTURE(chunk);
    xb::expat_reader_options opts;
    opts.parse_chunk_size = chunk;
    opts.max_text_bytes = 3;
    opts.max_retained_bytes = 2;
    // Only one byte remains after the start name. A single callback can
    // cross both limits, but retained data always runs out first.
    for (const auto xml :
         {"<r>abcdef</r>", "<r a='abc'/>", "<r xmlns:p='urn:x'/>", "<long/>"}) {
      CAPTURE(xml);
      CHECK_THROWS_WITH(
          xb::expat_reader(xml, opts),
          Catch::Matchers::ContainsSubstring("max_retained_bytes"));
    }
    opts.max_events = 0;
    CHECK_THROWS_WITH(xb::expat_reader("<r/>", opts),
                      Catch::Matchers::ContainsSubstring("max_events"));
  }
}

TEST_CASE("the production reader coalesces text across processing instructions",
          "[expat_reader]") {
  xb::expat_reader_options options;
  options.max_events = 3;
  options.parse_chunk_size = 1;
  xb::expat_reader reader("<r>a<?pi data?>b</r>", options);
  REQUIRE(reader.read());
  CHECK(reader.node_type() == xb::xml_node_type::start_element);
  REQUIRE(reader.read());
  CHECK(reader.node_type() == xb::xml_node_type::characters);
  CHECK(reader.text() == "ab");
  REQUIRE(reader.read());
  CHECK(reader.node_type() == xb::xml_node_type::end_element);
  CHECK_FALSE(reader.read());
}
