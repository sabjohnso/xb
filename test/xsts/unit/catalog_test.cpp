// Laws of the XSTS catalog reader (catalog.hpp).

#include "catalog.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xsts;

  const fs::path base = "/suite/ibmMeta";

  // -- A writer of test set documents, for the property --------------------

  // How to write the suite elements: with the prefix "ts", or in the
  // default namespace.
  struct style {
    bool prefixed = true;

    std::string
    name(const std::string& local) const {
      return prefixed ? "ts:" + local : local;
    }
  };

  rc::Gen<std::string>
  gen_space() {
    return rc::gen::element<std::string>(" ", "  ", "\t", "\n ", " \r\n");
  }

  // The tokens with random white space between them and around them.
  std::string
  render_tokens(const version_tokens& tokens) {
    std::string text = *rc::gen::element<std::string>("", " ");
    for (const auto& t : tokens)
      text += t + *gen_space();
    return text;
  }

  // An attribute "version", or nothing when the list is empty.
  std::string
  render_version(const version_tokens& tokens) {
    if (tokens.empty())
      return *rc::gen::element<std::string>("", " version=\"\"");
    return " version=\"" + render_tokens(tokens) + '"';
  }

  // Elements that the reader must ignore: an annotation, a foreign element
  // with suite elements inside, and a foreign element with a suite name.
  std::string
  noise(const style& s) {
    switch (*rc::gen::inRange(0, 4)) {
      case 0:
        return "<" + s.name("annotation") + "><" + s.name("documentation") +
               ">text</" + s.name("documentation") + "></" +
               s.name("annotation") + ">";
      case 1:
        return "<o:x xmlns:o=\"urn:other\"><" + s.name("schemaTest") +
               " name=\"hidden\"/></o:x>";
      case 2:
        return "<o:testGroup xmlns:o=\"urn:other\" name=\"foreign\"/>"
               "<o:schemaTest xmlns:o=\"urn:other\" name=\"foreign\"/>";
      default:
        return "";
    }
  }

  // The href of a document, relative to the base, so that its normal form
  // is `document`.
  std::string
  render_href(const fs::path& document) {
    const auto relative = document.lexically_relative(base).generic_string();
    return *rc::gen::arbitrary<bool>() ? relative : "./" + relative;
  }

  std::string
  render_test(const test_case& t, const style& s) {
    const auto element =
        s.name(t.kind == test_kind::schema ? "schemaTest" : "instanceTest");
    const auto document = s.name(
        t.kind == test_kind::schema ? "schemaDocument" : "instanceDocument");
    std::string text = "<" + element + " name=\"" + t.name + '"' +
                       render_version(t.version) + ">" + noise(s);
    for (const auto& d : t.documents)
      text += "<" + document + " xlink:href=\"" + render_href(d) + "\"/>";
    for (const auto& e : t.expected)
      text += "<" + s.name("expected") + " validity=\"" + e.validity + '"' +
              render_version(e.version) + "/>";
    if (!t.status.empty())
      text += "<" + s.name("current") + " status=\"" + t.status +
              "\" date=\"2010-01-01\"/>";
    return text + noise(s) + "</" + element + ">";
  }

  std::string
  render(const test_set& set, const style& s) {
    const auto ns = std::string(s.prefixed ? "xmlns:ts" : "xmlns") +
                    "=\"http://www.w3.org/XML/2004/xml-schema-test-suite/\"";
    std::string text = "<?xml version=\"1.0\"?>\n<" + s.name("testSet") + " " +
                       ns +
                       " xmlns:xlink=\"http://www.w3.org/1999/xlink\""
                       " name=\"" +
                       set.name + "\" contributor=\"" + set.contributor + '"' +
                       render_version(set.version) + ">" + noise(s);
    for (const auto& g : set.groups) {
      text += "<" + s.name("testGroup") + " name=\"" + g.name + '"' +
              render_version(g.version) + ">" + noise(s);
      if (g.schema_test) text += render_test(*g.schema_test, s);
      for (const auto& t : g.instance_tests)
        text += render_test(t, s) + noise(s);
      text += "</" + s.name("testGroup") + ">";
    }
    return text + "</" + s.name("testSet") + ">\n";
  }

  // -- Generators of catalog values ------------------------------------------

  rc::Gen<std::string>
  gen_name() {
    return rc::gen::element<std::string>("a", "b1", "s3_3_6v01", "addA001");
  }

  rc::Gen<version_tokens>
  gen_version() {
    return rc::gen::container<version_tokens>(rc::gen::element<std::string>(
        "1.0", "1.1", "full-xpath-in-CTA", "Unicode_4.0.0"));
  }

  rc::Gen<test_case>
  gen_test(test_kind kind) {
    return rc::gen::exec([kind] {
      test_case t;
      t.name = *gen_name();
      t.kind = kind;
      t.version = *gen_version();
      const auto count =
          kind == test_kind::schema ? *rc::gen::inRange(1, 3) : 1;
      for (int i = 0; i < count; ++i)
        t.documents.push_back(
            base.parent_path() /
            *rc::gen::element<std::string>("ibmData/a.xsd", "msData/b c.xml",
                                           "ibmData/valid/d.xml"));
      const auto expected = *rc::gen::inRange(0, 3);
      for (int i = 0; i < expected; ++i)
        t.expected.push_back({*rc::gen::element<std::string>("valid", "invalid",
                                                             "indeterminate"),
                              *gen_version()});
      t.status = *rc::gen::element<std::string>("", "accepted", "queried");
      return t;
    });
  }

  rc::Gen<test_set>
  gen_test_set() {
    return rc::gen::exec([] {
      test_set set;
      set.name = *gen_name();
      set.contributor = *rc::gen::element<std::string>("IBM", "Microsoft");
      set.version = *gen_version();
      const auto groups = *rc::gen::inRange(0, 4);
      for (int i = 0; i < groups; ++i) {
        test_group g;
        g.name = *gen_name();
        g.version = *gen_version();
        if (*rc::gen::arbitrary<bool>())
          g.schema_test = *gen_test(test_kind::schema);
        const auto instances = *rc::gen::inRange(0, 3);
        for (int j = 0; j < instances; ++j)
          g.instance_tests.push_back(*gen_test(test_kind::instance));
        set.groups.push_back(g);
      }
      return set;
    });
  }

} // namespace

TEST_CASE("A test set reads back from its document, whatever the prefix, "
          "white space and foreign elements",
          "[xsts][catalog]") {
  CHECK(rc::check([] {
    const auto set = *gen_test_set();
    const style s{*rc::gen::arbitrary<bool>()};
    RC_ASSERT(parse_test_set(render(set, s), base) == set);
  }));
}

TEST_CASE("A test set gives its fields", "[xsts][catalog]") {
  const auto set = parse_test_set(R"(<?xml version="1.0"?>
<ts:testSet xmlns:ts="http://www.w3.org/XML/2004/xml-schema-test-suite/"
            xmlns:xlink="http://www.w3.org/1999/xlink"
            name="allGroup" contributor="IBM" version="1.1">
  <ts:testGroup name="g1" version="1.0 full-xpath-in-CTA">
    <ts:schemaTest name="g1s">
      <ts:schemaDocument xlink:href="../ibmData/valid/a.xsd"/>
      <ts:expected validity="valid" version="1.1"/>
      <ts:current date="2010-12-01" status="accepted"/>
    </ts:schemaTest>
  </ts:testGroup>
</ts:testSet>
)",
                                  base);
  CHECK(set.name == "allGroup");
  CHECK(set.contributor == "IBM");
  CHECK(set.version == version_tokens{"1.1"});
  REQUIRE(set.groups.size() == 1);
  CHECK(set.groups[0].version == version_tokens{"1.0", "full-xpath-in-CTA"});
  REQUIRE(set.groups[0].schema_test.has_value());
  const auto& s = *set.groups[0].schema_test;
  CHECK(s.documents == std::vector<fs::path>{"/suite/ibmData/valid/a.xsd"});
  CHECK(s.expected == std::vector<expected_result>{{"valid", {"1.1"}}});
  CHECK(s.status == "accepted");
}

TEST_CASE("A group with two schema tests throws", "[xsts][catalog]") {
  CHECK_THROWS_AS(parse_test_set(R"(<testSet
      xmlns="http://www.w3.org/XML/2004/xml-schema-test-suite/" name="s">
    <testGroup name="g"><schemaTest name="a"/><schemaTest name="b"/></testGroup>
  </testSet>)",
                                 base),
                  std::runtime_error);
}

TEST_CASE("A suite gives the test sets that it refers to, in order",
          "[xsts][catalog]") {
  const std::string suite = R"(<?xml version="1.0"?>
<ts:testSuite xmlns:ts="http://www.w3.org/XML/2004/xml-schema-test-suite/"
              xmlns:xlink="http://www.w3.org/1999/xlink"
              name="TS" releaseDate="2007-06-15" schemaVersion="x">
  <ts:annotation><ts:documentation>Ignored</ts:documentation></ts:annotation>
  <o:testSetRef xmlns:o="urn:other" xlink:href="foreign/x.testSet"/>
  <ts:testSetRef xlink:href="common/introspection.testSet"/>
  <ts:testSetRef xlink:href="./msMeta/Additional_w3c.xml"/>
</ts:testSuite>
)";
  CHECK(parse_suite(suite, "/suite") ==
        std::vector<fs::path>{"/suite/common/introspection.testSet",
                              "/suite/msMeta/Additional_w3c.xml"});
}

TEST_CASE("A test set that is not well-formed throws", "[xsts][catalog]") {
  CHECK_THROWS_AS(parse_test_set("<testSet>", base), std::runtime_error);
}
