#include "report.hpp"

namespace xb::relaxng_suite {

  namespace {

    std::string
    line(const std::string& label, const role_count& count,
         const std::string& passed_word, const std::string& failed_word) {
      return label + ": " + std::to_string(count.passed) + " " + passed_word +
             ", " + std::to_string(count.failed) + " " + failed_word + ", " +
             std::to_string(count.not_checked) + " not checked\n";
    }

  } // namespace

  role_count
  count_results(const std::vector<test_result>& results, check_role role) {
    return suite::tally_of(
        results, [role](const test_result& r) { return r.role == role; });
  }

  std::string
  format_summary(std::size_t test_cases,
                 const std::vector<test_result>& results,
                 std::size_t known_failures) {
    return "test cases: " + std::to_string(test_cases) + "\n" +
           line("incorrect schemas",
                count_results(results, check_role::incorrect_schema), "refused",
                "not refused") +
           line("correct schemas",
                count_results(results, check_role::correct_schema), "loaded",
                "not loaded") +
           line("valid documents",
                count_results(results, check_role::valid_document), "accepted",
                "refused") +
           line("invalid documents",
                count_results(results, check_role::invalid_document), "refused",
                "accepted") +
           "known failures: " + std::to_string(known_failures) + "\n";
  }

} // namespace xb::relaxng_suite
