#pragma once
/// @file
/// Runs the tests of the catalog through a processor.
///
/// Laws (unit/runner_test.cpp checks them with a fake processor):
///   - run_tests gives one result for each test, in the order of the tests,
///     except for a test of the type error: it has no result, because the
///     specification allows both outcomes.
///   - The expected verdict of a not-wf test is invalid (the processor
///     refuses the document).  The expected verdict of a valid test is valid,
///     and of an invalid test invalid.
///   - A not-wf test gives the text of the document to check_well_formed.
///     When the document has an external subset that the runner can read
///     (relative to the document), the external subset is merged into the
///     document first (merge_external_subset).
///   - A valid or an invalid test gives validate the DTD and the document
///     with the merged subsets.  The DTD is the internal subset, a line
///     feed, and the external subset without its text declaration.
///   - A test with NAMESPACE="no" (a document that is well-formed XML 1.0,
///     and not namespace-well-formed) is run as a not-wf test, whatever its
///     type: xb reads with namespaces, so the suite expects the refusal
///     (Namespaces in XML 1.0, section 8).
///   - The actual verdict is not_checked, with a detail, and the processor is
///     not called, for a document that cannot be read.  A not-wf test with
///     an external subset that cannot be read is still checked, with the
///     document as it is.
///   - A valid or an invalid test whose validity cannot be checked (the
///     document has no DOCTYPE, the external subset cannot be read, or the
///     processor cannot read the DTD) still gets the well-formedness check:
///     the documents of these tests are well-formed, so the expected verdict
///     is valid, and the result passes when the processor accepts the
///     document.  When it refuses it, the detail is the reason that the
///     validity could not be checked, "; well-formedness check: ", and the
///     detail of the processor.
///   - A result that did not pass always has a detail.  When the processor
///     gives none (it accepted a document that the test expects invalid), the
///     detail is "xb accepted the document".

#include "catalog.hpp"
#include "processor.hpp"
#include "suite/result.hpp"

#include <string>
#include <vector>

namespace xb::xmlconf_suite {

  /// The result of one test: the shared result, and the type of the test.
  struct test_result : suite::test_result {
    test_type type = test_type::valid;
  };

  std::vector<test_result>
  run_tests(const std::vector<conformance_test>& tests, const processor& proc);

} // namespace xb::xmlconf_suite
