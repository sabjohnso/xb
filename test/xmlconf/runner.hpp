#pragma once
#include "catalog.hpp"
#include "processor.hpp"

namespace xb::xmlconf_suite {
  struct test_result : suite::test_result {
    test_type type = test_type::valid;
    bool output = false;
    bool syntax_only = false;
    std::string validation_failure;
  };

  // One syntax/validity result per non-error case, plus an independent
  // #output result for each requested comparison.
  std::vector<test_result>
  run_tests(const std::vector<conformance_test>& tests, const processor& proc,
            const fixtures& resources = {});
} // namespace xb::xmlconf_suite
