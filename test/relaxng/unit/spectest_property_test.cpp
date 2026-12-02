// Properties of parse_spectest (spectest.hpp) on generated spectest files:
// the cases come in document order, with the same numbers, sections, kinds
// and documents, and with ids that are different from each other.

#include "spectest.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <set>
#include <string>
#include <vector>

namespace {

  using namespace xb::relaxng_suite;

  struct generated_case {
    std::string section;
    bool correct = false;
    std::string schema;
    std::vector<std::string> valid;
    std::vector<std::string> invalid;
  };

  std::string
  document_text(int number) {
    return "<d" + std::to_string(number) + "><i/></d" + std::to_string(number) +
           ">";
  }

  generated_case
  gen_case(int number) {
    generated_case c;
    c.section = *rc::gen::element<std::string>("3", "4.1", "4.10", "7.2");
    c.correct = *rc::gen::arbitrary<bool>();
    c.schema = "<s" + std::to_string(number) + "/>";
    if (c.correct) {
      for (auto n = *rc::gen::inRange(0, 4); n > 0; --n)
        c.valid.push_back(document_text(number * 10 + n));
      for (auto n = *rc::gen::inRange(0, 4); n > 0; --n)
        c.invalid.push_back(document_text(number * 100 + n));
    }
    return c;
  }

  // The element of one case.  Each document is on its own, between its tags.
  std::string
  case_element(const generated_case& c) {
    std::string text = "<testCase><section>" + c.section + "</section>" +
                       (c.correct ? "<correct>" : "<incorrect>") + c.schema +
                       (c.correct ? "</correct>" : "</incorrect>");
    for (const auto& v : c.valid)
      text += "<valid>" + v + "</valid>";
    for (const auto& i : c.invalid)
      text += "<invalid>" + i + "</invalid>";
    return text + "</testCase>";
  }

} // namespace

TEST_CASE("a generated spectest reads back in document order, with the "
          "same documents and with different ids",
          "[relaxng][spectest][property]") {
  CHECK(rc::check([] {
    std::vector<generated_case> cases;
    std::string text = "<testSuite>";
    // Cases at the top and in nested testSuite elements, in any order.
    const auto count = *rc::gen::inRange(0, 8);
    int depth = 0;
    for (int i = 0; i < count; ++i) {
      const auto action = *rc::gen::inRange(0, 3);
      if (action == 0 && depth < 3) {
        text += "<testSuite><author>a</author>";
        ++depth;
      } else if (action == 1 && depth > 0) {
        text += "</testSuite>";
        --depth;
      }
      cases.push_back(gen_case(i + 1));
      text += case_element(cases.back());
    }
    for (; depth > 0; --depth)
      text += "</testSuite>";
    text += "</testSuite>";

    const auto read = parse_spectest(text);
    RC_ASSERT(read.size() == cases.size());
    std::set<std::string> ids;
    for (std::size_t i = 0; i < read.size(); ++i) {
      RC_ASSERT(read[i].number == i + 1);
      RC_ASSERT(read[i].section == cases[i].section);
      RC_ASSERT(read[i].schema_is_correct == cases[i].correct);
      RC_ASSERT(read[i].schema == cases[i].schema);
      RC_ASSERT(read[i].valid == cases[i].valid);
      RC_ASSERT(read[i].invalid == cases[i].invalid);
      RC_ASSERT(ids.insert(schema_id(read[i])).second);
      for (std::size_t v = 1; v <= read[i].valid.size(); ++v)
        RC_ASSERT(ids.insert(valid_id(read[i], v)).second);
      for (std::size_t n = 1; n <= read[i].invalid.size(); ++n)
        RC_ASSERT(ids.insert(invalid_id(read[i], n)).second);
    }
  }));
}
