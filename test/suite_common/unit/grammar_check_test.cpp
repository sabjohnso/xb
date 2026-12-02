// Verdicts of the validator on the text of one document
// (suite/grammar_check.hpp).

#include "suite/grammar_check.hpp"

#include <xb/schema_documents.hpp>
#include <xb/schema_set.hpp>
#include <xb/validation/grammar.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <string>

#ifndef XB_SUITE_TEST_DATA_DIR
#error "XB_SUITE_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  using namespace xb::suite;

  xb::validation::grammar
  order_grammar() {
    xb::schema_set schemas;
    xb::add_schema_documents(
        {std::filesystem::path(XB_SUITE_TEST_DATA_DIR) / "order.xsd"}, schemas);
    schemas.resolve();
    return xb::validation::grammar::compile(schemas);
  }

  const std::string valid_text =
      "<order xmlns=\"urn:codegen\"><item>a</item><count>1</count></order>";

  // The valid text with up to four edits: a part is deleted, or a piece
  // from a small alphabet of markup is inserted.  Some results are valid,
  // some not valid, and many not well-formed.  Call it only in a property.
  std::string
  mutated_text() {
    auto text = valid_text;
    const auto edits = *rc::gen::inRange(0, 5);
    for (int i = 0; i < edits; ++i) {
      const auto at = *rc::gen::inRange<std::size_t>(0, text.size() + 1);
      if (*rc::gen::arbitrary<bool>()) {
        const auto length = *rc::gen::inRange<std::size_t>(0, 8);
        text.erase(at, length);
      } else {
        text.insert(at, *rc::gen::element<std::string>(
                            "<", ">", "/", "x", "&", " ", "\"", "<item>",
                            "</item>", "<count>", "2", "<!--", "]]>"));
      }
    }
    return text;
  }

  bool
  is_not_well_formed(const check_outcome& outcome) {
    return outcome.detail.rfind("not well-formed: ", 0) == 0U;
  }

} // namespace

TEST_CASE("A valid document is valid, with no detail",
          "[suite][grammar_check]") {
  const auto outcome = check_text(order_grammar(), "doc", valid_text);
  CHECK(outcome.result == verdict::valid);
  CHECK(outcome.detail.empty());
}

TEST_CASE("A document that is not valid is invalid, with the line of the "
          "first error and the name of the document",
          "[suite][grammar_check]") {
  const auto outcome = check_text(
      order_grammar(), "my document",
      "<order xmlns=\"urn:codegen\"><item>a</item><count>x</count></order>");
  CHECK(outcome.result == verdict::invalid);
  CHECK(outcome.detail.rfind("my document:1:", 0) == 0U);
  CHECK(outcome.detail.find("Invalid value") != std::string::npos);
}

TEST_CASE("A document that is not well-formed is invalid, with the reason",
          "[suite][grammar_check]") {
  const auto outcome = check_text(order_grammar(), "doc", "<order");
  CHECK(outcome.result == verdict::invalid);
  CHECK(outcome.detail.rfind("not well-formed: ", 0) == 0U);
  CHECK(outcome.detail.size() > std::string("not well-formed: ").size());
}

TEST_CASE("check_text never throws, and the text is valid exactly when the "
          "detail is empty",
          "[suite][grammar_check][property]") {
  const auto grammar = order_grammar();
  std::size_t valid = 0;
  std::size_t invalid = 0;
  std::size_t malformed = 0;
  CHECK(rc::check([&] {
    const auto text = mutated_text();
    // An exception that escapes fails the property.
    const auto outcome = check_text(grammar, "doc", text);
    RC_ASSERT((outcome.result == verdict::valid) == outcome.detail.empty());
    RC_ASSERT(outcome.result != verdict::not_checked);
    valid += outcome.result == verdict::valid;
    malformed += is_not_well_formed(outcome);
    invalid +=
        outcome.result == verdict::invalid && !is_not_well_formed(outcome);
  }));
  // The generator reaches the three kinds of text.
  CHECK(valid > 0);
  CHECK(invalid > 0);
  CHECK(malformed > 0);
}

TEST_CASE("The malformed policy changes the outcome only for a text that is "
          "not well-formed",
          "[suite][grammar_check][property]") {
  const auto grammar = order_grammar();
  const malformed_policy policy{verdict::not_checked, "cannot read: "};
  CHECK(rc::check([&] {
    const auto text = mutated_text();
    const auto plain = check_text(grammar, "doc", text);
    const auto with_policy = check_text(grammar, "doc", text, policy);
    if (is_not_well_formed(plain)) {
      RC_ASSERT(with_policy.result == verdict::not_checked);
      RC_ASSERT(with_policy.detail ==
                "cannot read: " + plain.detail.substr(
                                      std::string("not well-formed: ").size()));
    } else {
      RC_ASSERT(with_policy.result == plain.result);
      RC_ASSERT(with_policy.detail == plain.detail);
    }
  }));
}

TEST_CASE("The policy gives the verdict and the wording for a document that "
          "is not well-formed, and changes nothing else",
          "[suite][grammar_check]") {
  const malformed_policy policy{verdict::not_checked, "cannot read: "};
  const auto broken = check_text(order_grammar(), "doc", "<order", policy);
  CHECK(broken.result == verdict::not_checked);
  CHECK(broken.detail.rfind("cannot read: ", 0) == 0U);
  CHECK(check_text(order_grammar(), "doc", valid_text, policy).result ==
        verdict::valid);
}
