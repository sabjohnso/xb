#include "runner.hpp"

#include "suite/file_io.hpp"

namespace xb::relaxng_suite {

  namespace {

    namespace fs = std::filesystem;

    void
    write_case_files(const test_case& test, const fs::path& dir) {
      suite::write_file(dir / "schema.rng", test.schema);
      for (const auto& resource : test.resources)
        suite::write_file(dir / resource.path, resource.text);
    }

    test_result
    schema_result(const test_case& test, const load_outcome& loaded) {
      test_result result;
      result.id = schema_id(test);
      result.role = test.schema_is_correct ? check_role::correct_schema
                                           : check_role::incorrect_schema;
      result.expected =
          test.schema_is_correct ? verdict::valid : verdict::invalid;
      result.actual = loaded.outcome.result;
      result.detail = loaded.outcome.detail;
      return result;
    }

    test_result
    document_result(std::string id, check_role role, verdict expected,
                    const std::string& document, const load_outcome& loaded) {
      test_result result;
      result.id = std::move(id);
      result.role = role;
      result.expected = expected;
      if (loaded.schema) {
        const auto outcome = loaded.schema->check(document);
        result.actual = outcome.result;
        result.detail = outcome.detail;
      } else {
        result.actual = verdict::not_checked;
        result.detail = "the schema did not load";
      }
      return result;
    }

    void
    run_case(const test_case& test, const processor& proc, const fs::path& dir,
             std::vector<test_result>& results) {
      write_case_files(test, dir);
      const auto loaded = proc.load(dir / "schema.rng");
      results.push_back(schema_result(test, loaded));
      for (std::size_t i = 0; i < test.valid.size(); ++i)
        results.push_back(
            document_result(valid_id(test, i + 1), check_role::valid_document,
                            verdict::valid, test.valid[i], loaded));
      for (std::size_t i = 0; i < test.invalid.size(); ++i)
        results.push_back(document_result(
            invalid_id(test, i + 1), check_role::invalid_document,
            verdict::invalid, test.invalid[i], loaded));
    }

  } // namespace

  std::vector<test_result>
  run_cases(const std::vector<test_case>& cases, const processor& proc,
            const fs::path& work) {
    std::vector<test_result> results;
    for (const auto& test : cases)
      run_case(test, proc, work / ("case-" + std::to_string(test.number)),
               results);
    return results;
  }

} // namespace xb::relaxng_suite
