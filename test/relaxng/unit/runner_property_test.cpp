// Properties of run_cases (runner.hpp) with a processor that gives one verdict
// for each load and one for each check: the table of passes for each role
// and each pair of verdicts is the expected table, the results come in the
// order of the test cases, and a result that is not_checked is never a pass.

#include "runner.hpp"

#include "testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <memory>
#include <string>
#include <vector>

namespace {

  using namespace xb::relaxng_suite;
  using xb::suite::testing::scratch_directory;

  class uniform_processor final : public processor {
  public:
    uniform_processor(verdict load_verdict, verdict check_verdict)
        : load_verdict_(load_verdict), check_verdict_(check_verdict) {}

    // A schema exactly when the verdict is valid (processor.hpp).
    load_outcome
    load(const std::filesystem::path&, const resource_map&) const override {
      load_outcome out;
      out.outcome = {load_verdict_, load_verdict_ == verdict::valid ? "" : "x"};
      if (load_verdict_ == verdict::valid)
        out.schema = std::make_unique<schema>(check_verdict_);
      return out;
    }

  private:
    class schema final : public loaded_schema {
    public:
      explicit schema(verdict v) : verdict_(v) {}

      check_outcome
      check(const std::string&) const override {
        return {verdict_, verdict_ == verdict::valid ? "" : "y"};
      }

    private:
      verdict verdict_;
    };

    verdict load_verdict_;
    verdict check_verdict_;
  };

  rc::Gen<std::vector<test_case>>
  gen_cases() {
    return rc::gen::exec([] {
      std::vector<test_case> cases;
      const auto count = *rc::gen::inRange(0, 6);
      for (int i = 0; i < count; ++i) {
        test_case c;
        c.number = static_cast<std::size_t>(i + 1);
        c.section = "s" + std::to_string(i);
        c.schema_is_correct = *rc::gen::arbitrary<bool>();
        c.schema = "<x/>";
        if (c.schema_is_correct) {
          c.valid.assign(*rc::gen::inRange<std::size_t>(0, 4), "<v/>");
          c.invalid.assign(*rc::gen::inRange<std::size_t>(0, 4), "<i/>");
        }
        cases.push_back(c);
      }
      return cases;
    });
  }

  bool
  expected_pass(check_role role, verdict load, verdict check) {
    if (role == check_role::incorrect_schema) {
      return load == verdict::invalid;
    } else if (role == check_role::correct_schema) {
      return load == verdict::valid;
    } else if (role == check_role::valid_document) {
      return load == verdict::valid && check == verdict::valid;
    } else {
      return load == verdict::valid && check == verdict::invalid;
    }
  }

  const std::vector<verdict> all_verdicts = {verdict::valid, verdict::invalid,
                                             verdict::not_checked};

} // namespace

TEST_CASE("the pass table is the expected table for each role and each pair "
          "of verdicts",
          "[relaxng][runner][property]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    const auto cases = *gen_cases();
    const auto load = *rc::gen::elementOf(all_verdicts);
    const auto check = *rc::gen::elementOf(all_verdicts);
    const auto results =
        run_cases(cases, uniform_processor(load, check), scratch.path());
    std::size_t at = 0;
    const auto next = [&](const std::string& id, check_role role) {
      RC_ASSERT(at < results.size());
      const auto& r = results[at++];
      RC_ASSERT(r.id == id);
      RC_ASSERT(r.role == role);
      RC_ASSERT(r.passed() == expected_pass(role, load, check));
      if (r.actual == verdict::not_checked) RC_ASSERT_FALSE(r.passed());
    };
    for (const auto& c : cases) {
      next(schema_id(c), c.schema_is_correct ? check_role::correct_schema
                                             : check_role::incorrect_schema);
      for (std::size_t i = 1; i <= c.valid.size(); ++i)
        next(valid_id(c, i), check_role::valid_document);
      for (std::size_t i = 1; i <= c.invalid.size(); ++i)
        next(invalid_id(c, i), check_role::invalid_document);
    }
    RC_ASSERT(at == results.size());
  }));
}

TEST_CASE("a schema that did not load gives not_checked for each document",
          "[relaxng][runner][property]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    const auto cases = *gen_cases();
    const auto load = *rc::gen::element(verdict::invalid, verdict::not_checked);
    const auto results = run_cases(
        cases, uniform_processor(load, verdict::valid), scratch.path());
    for (const auto& r : results) {
      if (r.role == check_role::valid_document ||
          r.role == check_role::invalid_document) {
        RC_ASSERT(r.actual == verdict::not_checked);
        RC_ASSERT_FALSE(r.passed());
      }
    }
  }));
}
