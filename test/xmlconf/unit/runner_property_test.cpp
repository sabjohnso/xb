// Properties of run_tests (runner.hpp) with a processor that gives one verdict
// for each check: the table of passes for each type of test and each verdict
// is the expected table, the results come in the order of the tests, and a
// result that is not_checked is never a pass.

#include "runner.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <string>
#include <vector>

#ifndef XB_XMLCONF_TEST_DATA_DIR
#error "XB_XMLCONF_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xmlconf_suite;

  // Gives the same verdict for the well-formedness check and for the
  // validity check.
  class uniform_processor final : public processor {
  public:
    explicit uniform_processor(verdict v) : verdict_(v) {}

    check_outcome
    check_well_formed(const input&) const override {
      return {verdict_, verdict_ == verdict::valid ? "" : "detail"};
    }

    check_outcome
    validate(const std::string&, const input&) const override {
      return {verdict_, verdict_ == verdict::valid ? "" : "detail"};
    }

  private:
    verdict verdict_;
  };

  const fs::path alpha = fs::path(XB_XMLCONF_TEST_DATA_DIR) / "alpha";

  // A document with a DOCTYPE, and a document without one.
  const std::vector<std::string> documents = {"internal.xml", "nodoctype.xml",
                                              "invalid.xml", "external.xml"};

  conformance_test
  make_test(int number, test_type type, const std::string& file,
            bool not_namespace_well_formed) {
    conformance_test t;
    t.id = "t" + std::to_string(number);
    t.type = type;
    t.document = alpha / file;
    t.part = "alpha";
    if (not_namespace_well_formed) t.namespaces = "no";
    return t;
  }

  // Whether the result passes, written from the rules of runner.hpp.  The
  // document has a DOCTYPE exactly when the file is not nodoctype.xml.
  bool
  expected_pass(const conformance_test& t, verdict given) {
    if (t.document.filename() == "external.xml" &&
        t.type != test_type::not_wf && t.namespaces != "no")
      return false;
    const bool has_doctype = t.document.filename() != "nodoctype.xml";
    if (t.type == test_type::not_wf || t.namespaces == "no") {
      return given == verdict::invalid;
    } else if (!has_doctype || given == verdict::not_checked) {
      // The validity was not checked: the well-formedness check expects
      // that the processor accepts the document.
      return given == verdict::valid;
    } else {
      return given ==
             (t.type == test_type::valid ? verdict::valid : verdict::invalid);
    }
  }

  rc::Gen<std::vector<conformance_test>>
  gen_tests() {
    return rc::gen::exec([] {
      std::vector<conformance_test> tests;
      const auto count = *rc::gen::inRange(0, 12);
      for (int i = 0; i < count; ++i)
        tests.push_back(make_test(
            i,
            *rc::gen::element(test_type::valid, test_type::invalid,
                              test_type::not_wf, test_type::error),
            *rc::gen::elementOf(documents), *rc::gen::arbitrary<bool>()));
      return tests;
    });
  }

} // namespace

TEST_CASE("the pass table is the expected table for each type and each "
          "verdict of the processor",
          "[xmlconf][runner][property]") {
  CHECK(rc::check([] {
    const auto tests = *gen_tests();
    const auto given = *rc::gen::element(verdict::valid, verdict::invalid,
                                         verdict::not_checked);
    const auto results = run_tests(tests, uniform_processor(given));
    std::size_t at = 0;
    for (const auto& test : tests) {
      if (test.type == test_type::error) continue;
      RC_ASSERT(at < results.size());
      const auto& result = results[at++];
      RC_ASSERT(result.id == test.id);
      RC_ASSERT(result.type == test.type);
      RC_ASSERT(result.passed() == expected_pass(test, given));
    }
    RC_ASSERT(at == results.size());
  }));
}

TEST_CASE("a result of the processor that is not_checked is never a pass",
          "[xmlconf][runner][property]") {
  CHECK(rc::check([] {
    const auto results =
        run_tests(*gen_tests(), uniform_processor(verdict::not_checked));
    for (const auto& result : results) {
      RC_ASSERT_FALSE(result.passed());
      RC_ASSERT(result.actual == verdict::not_checked);
      RC_ASSERT_FALSE(result.detail.empty());
    }
  }));
}

TEST_CASE("each failure has a detail, whatever the verdict",
          "[xmlconf][runner][property]") {
  CHECK(rc::check([] {
    const auto given = *rc::gen::element(verdict::valid, verdict::invalid,
                                         verdict::not_checked);
    for (const auto& result : run_tests(*gen_tests(), uniform_processor(given)))
      if (!result.passed()) RC_ASSERT_FALSE(result.detail.empty());
  }));
}
