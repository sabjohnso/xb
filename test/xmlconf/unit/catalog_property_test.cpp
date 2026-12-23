// Properties of the catalog reader and of the selection (catalog.hpp) on
// generated catalogs: the tests come in document order with their ids, the
// xml:base values of two nested TESTCASES elements add up, and the selection
// is a filter that is idempotent and keeps the order.

#include "catalog.hpp"

#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xmlconf_suite;
  using xb::suite::testing::scratch_directory;

  // A generated TEST element and the values that the reader must give.
  struct generated_test {
    conformance_test expected;
    std::string text; ///< The element.
  };

  std::string
  attribute_text(const char* name, const std::string& value) {
    return value.empty() ? std::string()
                         : std::string(" ") + name + "=\"" + value + "\"";
  }

  generated_test
  gen_test(int number, const fs::path& base) {
    generated_test g;
    auto& t = g.expected;
    t.id = "t" + std::to_string(number);
    t.type = *rc::gen::element(test_type::valid, test_type::invalid,
                               test_type::not_wf, test_type::error);
    const auto uri = *rc::gen::element<std::string>("a.xml", "sub/b.xml",
                                                    "../up/c.xml", "d.xml");
    t.document = (base / uri).lexically_normal();
    t.output = (base / "out" / uri).lexically_normal();
    t.output3 = (base / "third" / uri).lexically_normal();
    t.recommendation = *rc::gen::element<std::string>(
        "", "XML1.0", "XML1.0-errata4e", "XML1.1", "NS1.0", "NS1.0-errata1e",
        "NS1.1");
    t.edition =
        *rc::gen::element<std::string>("", "5", "1 2 3 4", "4 5", "1 2 3 4 5");
    t.version = *rc::gen::element<std::string>("", "1.0", "1.1", "1.0 1.1");
    t.namespaces = *rc::gen::element<std::string>("", "no", "yes");
    g.text = "<TEST TYPE=\"" + std::string(to_string(t.type)) + "\" ID=\"" +
             t.id + "\" URI=\"" + uri + "\"" +
             attribute_text("RECOMMENDATION", t.recommendation) +
             attribute_text("OUTPUT", "out/" + uri) +
             attribute_text("OUTPUT3", "third/" + uri) +
             attribute_text("EDITION", t.edition) +
             attribute_text("VERSION", t.version) +
             attribute_text("NAMESPACE", t.namespaces) +
             " SECTIONS=\"1\">text</TEST>\n";
    return g;
  }

  // The first component of the document below `dir`, from the text of the
  // paths: ".." for a document outside of `dir`.  It does not use
  // lexically_relative, which the reader uses.
  std::string
  first_component(const fs::path& document, const fs::path& dir) {
    const auto below = dir.lexically_normal().generic_string() + "/";
    const auto text = document.generic_string();
    if (text.rfind(below, 0) == 0) {
      const auto rest = text.substr(below.size());
      return rest.substr(0, rest.find('/'));
    } else {
      return "..";
    }
  }

  struct generated_catalog {
    std::string text;
    std::vector<conformance_test> expected; ///< In document order.
  };

  // Tests at the top, in a TESTCASES element with xml:base, and in a
  // TESTCASES element in it with another xml:base.  `dir` is the directory
  // of the catalog file.
  generated_catalog
  gen_catalog(const fs::path& dir) {
    generated_catalog c;
    c.text = "<?xml version=\"1.0\"?>\n<TESTSUITE>\n";
    int number = 0;
    const auto add = [&](const fs::path& base) {
      auto g = gen_test(number++, base);
      g.expected.part = first_component(g.expected.document, dir);
      c.text += g.text;
      c.expected.push_back(g.expected);
    };
    const auto sections = *rc::gen::inRange(0, 4);
    for (int s = 0; s < sections; ++s) {
      // A base can be empty, have no slash at the end, or go up one level.
      const auto base1 =
          *rc::gen::element<std::string>("", "alpha/", "beta/", "../x/", "x");
      const auto base2 =
          *rc::gen::element<std::string>("", "x/", "y/z/", "w", "../v/");
      c.text += "<TESTCASES xml:base=\"" + base1 + "\">\n";
      for (auto n = *rc::gen::inRange(0, 3); n > 0; --n)
        add(dir / base1);
      c.text += "<TESTCASES xml:base=\"" + base2 + "\">\n";
      for (auto n = *rc::gen::inRange(0, 3); n > 0; --n)
        add(dir / base1 / base2);
      c.text += "</TESTCASES>\n";
      for (auto n = *rc::gen::inRange(0, 2); n > 0; --n)
        add(dir / base1);
      c.text += "</TESTCASES>\n";
      for (auto n = *rc::gen::inRange(0, 2); n > 0; --n)
        add(dir);
    }
    c.text += "</TESTSUITE>\n";
    return c;
  }

  std::vector<std::string>
  words_of(const std::string& text) {
    std::istringstream in(text);
    std::vector<std::string> words;
    for (std::string w; in >> w;)
      words.push_back(w);
    return words;
  }

  bool
  has_word(const std::string& text, const std::string& word) {
    const auto words = words_of(text);
    return std::find(words.begin(), words.end(), word) != words.end();
  }

  // The selection, written again from its rules.
  bool
  reference_selected(const conformance_test& t) {
    const bool recommendation = t.recommendation.empty() ||
                                t.recommendation.rfind("XML1.0", 0) == 0 ||
                                t.recommendation.rfind("NS1.0", 0) == 0;
    const bool version = t.version.empty() || has_word(t.version, "1.0");
    const bool edition = t.edition.empty() || has_word(t.edition, "5");
    return recommendation && version && edition;
  }

  rc::Gen<std::vector<conformance_test>>
  gen_tests() {
    return rc::gen::exec([] {
      std::vector<conformance_test> tests;
      const auto count = *rc::gen::inRange(0, 12);
      for (int i = 0; i < count; ++i)
        tests.push_back(gen_test(i, "/s").expected);
      return tests;
    });
  }

  std::vector<std::string>
  ids(const std::vector<conformance_test>& tests) {
    std::vector<std::string> out;
    for (const auto& t : tests)
      out.push_back(t.id);
    return out;
  }

} // namespace

TEST_CASE("a generated catalog reads back in document order with the same "
          "ids, types, files, parts and attributes",
          "[xmlconf][catalog][property]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    const auto generated = gen_catalog(scratch.path());
    xb::suite::write_file(scratch.path() / "xmlconf.xml", generated.text);
    const auto tests = read_catalog(scratch.path() / "xmlconf.xml");
    RC_ASSERT(tests.size() == generated.expected.size());
    for (std::size_t i = 0; i < tests.size(); ++i) {
      const auto& got = tests[i];
      const auto& want = generated.expected[i];
      RC_ASSERT(got.id == want.id);
      RC_ASSERT(got.type == want.type);
      RC_ASSERT(got.document == want.document);
      RC_ASSERT(got.output == want.output);
      RC_ASSERT(got.output3 == want.output3);
      RC_ASSERT(got.part == want.part);
      RC_ASSERT(got.recommendation == want.recommendation);
      RC_ASSERT(got.edition == want.edition);
      RC_ASSERT(got.version == want.version);
      RC_ASSERT(got.namespaces == want.namespaces);
    }
  }));
}

TEST_CASE("two nested xml:base values add up, nearest last",
          "[xmlconf][catalog]") {
  const scratch_directory scratch;
  xb::suite::write_file(
      scratch.path() / "xmlconf.xml",
      "<TESTSUITE><TESTCASES xml:base=\"one/\"><TESTCASES "
      "xml:base=\"two/\"><TEST TYPE=\"valid\" ID=\"deep\" "
      "URI=\"f.xml\"/></TESTCASES><TEST TYPE=\"valid\" ID=\"mid\" "
      "URI=\"g.xml\"/></TESTCASES><TEST TYPE=\"valid\" ID=\"top\" "
      "URI=\"h.xml\"/></TESTSUITE>");
  const auto tests = read_catalog(scratch.path() / "xmlconf.xml");
  REQUIRE(tests.size() == 3);
  CHECK(tests[0].document == scratch.path() / "one" / "two" / "f.xml");
  CHECK(tests[0].part == "one");
  CHECK(tests[1].document == scratch.path() / "one" / "g.xml");
  CHECK(tests[2].document == scratch.path() / "h.xml");
  CHECK(tests[2].part == "h.xml");
}

TEST_CASE("an xml:base that goes up, has no slash at the end, or is empty "
          "gives the normal path and the first component",
          "[xmlconf][catalog]") {
  const scratch_directory scratch;
  xb::suite::write_file(
      scratch.path() / "xmlconf.xml",
      "<TESTSUITE>"
      "<TESTCASES xml:base=\"../x/\"><TEST TYPE=\"valid\" ID=\"up\" "
      "URI=\"f.xml\"/></TESTCASES>"
      "<TESTCASES xml:base=\"x\"><TEST TYPE=\"valid\" ID=\"bare\" "
      "URI=\"f.xml\"/></TESTCASES>"
      "<TESTCASES xml:base=\"\"><TEST TYPE=\"valid\" ID=\"empty\" "
      "URI=\"f.xml\"/></TESTCASES>"
      "<TESTCASES xml:base=\"x\"><TESTCASES xml:base=\"../y/\"><TEST "
      "TYPE=\"valid\" ID=\"nested\" URI=\"f.xml\"/></TESTCASES></TESTCASES>"
      "</TESTSUITE>");
  const auto tests = read_catalog(scratch.path() / "xmlconf.xml");
  REQUIRE(tests.size() == 4);
  CHECK(tests[0].document == scratch.path().parent_path() / "x" / "f.xml");
  CHECK(tests[0].part == "..");
  CHECK(tests[1].document == scratch.path() / "x" / "f.xml");
  CHECK(tests[1].part == "x");
  CHECK(tests[2].document == scratch.path() / "f.xml");
  CHECK(tests[2].part == "f.xml");
  CHECK(tests[3].document == scratch.path() / "y" / "f.xml");
  CHECK(tests[3].part == "y");
}

TEST_CASE("the selection is the filter of its rules, in order",
          "[xmlconf][catalog][property]") {
  CHECK(rc::check([] {
    const auto tests = *gen_tests();
    const auto selected = select_tests(tests);
    std::vector<conformance_test> expected;
    std::copy_if(tests.begin(), tests.end(), std::back_inserter(expected),
                 reference_selected);
    RC_ASSERT(ids(selected) == ids(expected));
    for (const auto& t : tests)
      RC_ASSERT(is_selected(t) == reference_selected(t));
  }));
}

TEST_CASE("the selection is idempotent and keeps the order",
          "[xmlconf][catalog][property]") {
  CHECK(rc::check([] {
    const auto tests = *gen_tests();
    const auto once = select_tests(tests);
    RC_ASSERT(ids(select_tests(once)) == ids(once));
    // The selected ids are a subsequence of the ids.
    const auto all = ids(tests);
    auto from = all.begin();
    for (const auto& id : ids(once)) {
      from = std::find(from, all.end(), id);
      RC_ASSERT(from != all.end());
      ++from;
    }
  }));
}
