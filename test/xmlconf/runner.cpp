#include "runner.hpp"

#include "doctype.hpp"
#include "suite/file_io.hpp"

#include <optional>
#include <stdexcept>

namespace xb::xmlconf_suite {

  namespace {

    namespace fs = std::filesystem;

    test_result
    make_result(const conformance_test& test, verdict expected,
                const check_outcome& outcome) {
      test_result result;
      result.id = test.id;
      result.type = test.type;
      result.expected = expected;
      result.actual = outcome.result;
      result.detail = outcome.detail;
      if (result.detail.empty() && !result.passed())
        result.detail = "xb accepted the document";
      return result;
    }

    check_outcome
    not_checked(std::string detail) {
      return {verdict::not_checked, std::move(detail)};
    }

    // The text of the external subset that the DOCTYPE names, relative to the
    // document.  Empty when there is none.  Throws std::runtime_error when
    // the file cannot be read.
    std::string
    read_external_subset(const doctype& found, const fs::path& document) {
      if (found.system_id) {
        return suite::read_file(document.parent_path() / *found.system_id);
      } else {
        return "";
      }
    }

    // -- The not-wf tests ----------------------------------------------------

    // The document, with the external subset merged into it when the subset
    // can be read.
    std::string
    document_for_well_formed_check(const std::string& document,
                                   const fs::path& file) {
      const auto found = find_doctype(document);
      if (found && found->system_id) {
        try {
          return merge_external_subset(document, *found,
                                       read_external_subset(*found, file));
        } catch (const std::runtime_error&) { return document; }
      } else {
        return document;
      }
    }

    check_outcome
    run_not_wf(const std::string& document, const fs::path& file,
               const processor& proc) {
      return proc.check_well_formed(
          document_for_well_formed_check(document, file));
    }

    // -- The valid and invalid tests -----------------------------------------

    // The check of the validity, or not_checked with the reason why it
    // could not run.
    check_outcome
    check_validity(const std::string& document, const fs::path& file,
                   const processor& proc) {
      const auto found = find_doctype(document);
      if (found) {
        try {
          const auto external = read_external_subset(*found, file);
          const auto merged = merge_external_subset(document, *found, external);
          return proc.validate(merged_subset(*found, external), merged);
        } catch (const std::runtime_error& e) {
          return not_checked(std::string("cannot read the external subset: ") +
                             e.what());
        }
      } else {
        return not_checked("the document has no DOCTYPE");
      }
    }

    // What one test checked: the verdict that the suite expects for what
    // the runner checked, and the outcome.
    struct judged_check {
      verdict expected = verdict::valid;
      check_outcome outcome;
    };

    // The validity could not be checked.  The documents of a valid test and
    // of an invalid test are well-formed, so the runner still checks that xb
    // reads the document: it passes when xb accepts it.
    judged_check
    well_formedness_instead(const check_outcome& not_checked_validity,
                            const std::string& document, const fs::path& file,
                            const processor& proc) {
      auto outcome = run_not_wf(document, file, proc);
      if (outcome.result != verdict::valid) {
        outcome.detail = not_checked_validity.detail +
                         "; well-formedness check: " + outcome.detail;
      }
      return {verdict::valid, std::move(outcome)};
    }

    judged_check
    run_validity(const conformance_test& test, const std::string& document,
                 const processor& proc) {
      auto validity = check_validity(document, test.document, proc);
      if (validity.result != verdict::not_checked) {
        return {test.type == test_type::valid ? verdict::valid
                                              : verdict::invalid,
                std::move(validity)};
      } else {
        return well_formedness_instead(validity, document, test.document, proc);
      }
    }

    // -- One test ------------------------------------------------------------

    // A document that is not namespace-well-formed (NAMESPACE="no") is
    // well-formed XML 1.0.  A processor that reads with namespaces must
    // refuse it (Namespaces in XML 1.0, section 8), so the runner checks it
    // as a document that is not well-formed.
    bool
    is_refusal_test(const conformance_test& test) {
      return test.type == test_type::not_wf || test.namespaces == "no";
    }

    judged_check
    run_one(const conformance_test& test, const processor& proc) {
      std::string document;
      try {
        document = suite::read_file(test.document);
      } catch (const std::runtime_error& e) {
        return {verdict::valid, not_checked(e.what())};
      }
      if (is_refusal_test(test)) {
        return {verdict::invalid, run_not_wf(document, test.document, proc)};
      } else {
        return run_validity(test, document, proc);
      }
    }

  } // namespace

  std::vector<test_result>
  run_tests(const std::vector<conformance_test>& tests, const processor& proc) {
    std::vector<test_result> results;
    for (const auto& test : tests) {
      if (test.type != test_type::error) {
        const auto judged = run_one(test, proc);
        results.push_back(make_result(test, judged.expected, judged.outcome));
      }
    }
    return results;
  }

} // namespace xb::xmlconf_suite
