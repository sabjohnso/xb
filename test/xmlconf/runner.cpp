#include "runner.hpp"
#include "doctype.hpp"
#include "suite/file_io.hpp"

namespace xb::xmlconf_suite {
  namespace {
    test_result
    judge(const conformance_test& test, verdict expected, check_outcome outcome,
          bool output = false) {
      test_result result;
      result.id = test.id + (output ? "#output" : "");
      result.type = test.type;
      result.output = output;
      result.expected = expected;
      result.actual = outcome.result;
      result.detail = std::move(outcome.detail);
      if (result.detail.empty() && !result.passed())
        result.detail = "xb accepted the document";
      return result;
    }

    test_result
    check(const conformance_test& test, const input& doc,
          const processor& proc) {
      if (test.type == test_type::not_wf || test.namespaces == "no")
        return judge(test, verdict::invalid, proc.check_well_formed(doc));

      const auto expected =
          test.type == test_type::valid ? verdict::valid : verdict::invalid;
      std::string reason = "the document has no DOCTYPE";
      bool attempted = false;
      if (const auto found = find_doctype(doc.text)) {
        std::string external;
        if (found->system_id)
          external = doc.resources.load(doc.file, *found->system_id).text;
        attempted = true;
        auto outcome = proc.validate(merged_subset(*found, external), doc);
        if (outcome.result != verdict::not_checked)
          return judge(test, expected, std::move(outcome));
        reason = std::move(outcome.detail);
      }
      auto syntax = proc.check_well_formed(doc);
      if (syntax.result != verdict::valid)
        syntax.detail = reason + "; well-formedness check: " + syntax.detail;
      else if (attempted)
        syntax.detail = reason;
      auto result = judge(test, verdict::valid, std::move(syntax));
      if (attempted) result.validation_failure = std::move(reason);
      result.syntax_only = result.actual != verdict::not_checked;
      return result;
    }

    check_outcome
    compare(const conformance_test& test, const input& doc,
            const processor& proc) {
      const bool third = !test.output3.empty();
      try {
        return proc.compare_output(
            doc, suite::read_file(third ? test.output3 : test.output), third);
      } catch (const std::exception& e) {
        return {verdict::not_checked,
                std::string("output unavailable: ") + e.what()};
      }
    }
  } // namespace

  std::vector<test_result>
  run_tests(const std::vector<conformance_test>& tests, const processor& proc,
            const fixtures& resources) {
    std::vector<test_result> results;
    for (const auto& test : tests) {
      if (test.type == test_type::error) continue;
      const bool output = !test.output.empty() || !test.output3.empty();
      input doc{{}, test.document, resources};
      try {
        doc.text = suite::read_file(test.document);
      } catch (const std::exception& e) {
        results.push_back(
            judge(test, verdict::valid, {verdict::not_checked, e.what()}));
        if (output)
          results.push_back(judge(test, verdict::valid,
                                  {verdict::not_checked, e.what()}, true));
        continue;
      }
      try {
        results.push_back(check(test, doc, proc));
      } catch (const std::exception& e) {
        results.push_back(
            judge(test, verdict::valid, {verdict::not_checked, e.what()}));
      }
      if (output)
        results.push_back(
            judge(test, verdict::valid, compare(test, doc, proc), true));
    }
    return results;
  }
} // namespace xb::xmlconf_suite
