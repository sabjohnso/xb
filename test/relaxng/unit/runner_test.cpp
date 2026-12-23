// Behavior of run_cases (runner.hpp) with a fake processor.

#include "fake_processor.hpp"
#include "runner.hpp"
#include "suite/file_io.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <unistd.h>

namespace {

  namespace fs = std::filesystem;
  using namespace xb::relaxng_suite;
  using xb::relaxng_suite::testing::fake_processor;
  using xb::suite::read_file;
  using xb::suite::write_file;

  class scratch_directory {
  public:
    scratch_directory()
        : path_(fs::temp_directory_path() /
                ("xb_relaxng_runner_test_" + std::to_string(::getpid()))) {
      fs::create_directories(path_);
    }

    ~scratch_directory() {
      std::error_code ignored;
      fs::remove_all(path_, ignored);
    }

    const fs::path&
    path() const {
      return path_;
    }

  private:
    fs::path path_;
  };

  test_case
  make_case(std::size_t number, bool correct, std::string schema) {
    test_case test;
    test.number = number;
    test.section = "3";
    test.schema_is_correct = correct;
    test.schema = std::move(schema);
    return test;
  }

  test_case
  correct_case() {
    auto test = make_case(1, true, "ok");
    test.valid = {"good", "bad"};
    test.invalid = {"bad", "good"};
    return test;
  }

} // namespace

TEST_CASE("the results of a case come in the order schema, valid, invalid",
          "[relaxng][runner]") {
  scratch_directory scratch;
  const auto results =
      run_cases({correct_case()}, fake_processor(), scratch.path());
  REQUIRE(results.size() == 5);
  CHECK(results[0].id == "3#case-1/schema");
  CHECK(results[1].id == "3#case-1/valid-1");
  CHECK(results[2].id == "3#case-1/valid-2");
  CHECK(results[3].id == "3#case-1/invalid-1");
  CHECK(results[4].id == "3#case-1/invalid-2");
}

TEST_CASE("the expected verdicts follow the kind of the check",
          "[relaxng][runner]") {
  scratch_directory scratch;
  const auto results = run_cases({correct_case(), make_case(2, false, "no")},
                                 fake_processor(), scratch.path());
  REQUIRE(results.size() == 6);
  CHECK(results[0].expected == verdict::valid);
  CHECK(results[0].role == check_role::correct_schema);
  CHECK(results[1].expected == verdict::valid);
  CHECK(results[1].role == check_role::valid_document);
  CHECK(results[3].expected == verdict::invalid);
  CHECK(results[3].role == check_role::invalid_document);
  CHECK(results[5].expected == verdict::invalid);
  CHECK(results[5].role == check_role::incorrect_schema);
}

TEST_CASE("the actual verdicts are the verdicts of the processor",
          "[relaxng][runner]") {
  scratch_directory scratch;
  const auto results =
      run_cases({correct_case()}, fake_processor(), scratch.path());
  CHECK(results[0].actual == verdict::valid);
  CHECK(results[1].actual == verdict::valid);
  CHECK(results[2].actual == verdict::invalid);
  CHECK(results[2].passed() == false);
  CHECK(results[3].actual == verdict::invalid);
  CHECK(results[4].actual == verdict::valid);
  CHECK(results[2].detail == "instance detail");
}

TEST_CASE("a schema that does not load leaves its documents not checked",
          "[relaxng][runner]") {
  scratch_directory scratch;
  auto test = make_case(1, true, "no");
  test.valid = {"good"};
  test.invalid = {"bad"};
  const auto results = run_cases({test}, fake_processor(), scratch.path());
  REQUIRE(results.size() == 3);
  CHECK(results[0].actual == verdict::invalid);
  CHECK(results[0].detail == "schema detail");
  CHECK(results[1].actual == verdict::not_checked);
  CHECK(results[2].actual == verdict::not_checked);
}

TEST_CASE("the runner passes resources in memory", "[relaxng][runner]") {
  scratch_directory scratch;
  auto test = make_case(7, true, "ok");
  test.resources = {{"x", "one"}, {"sub/y", "two"}};
  const fake_processor proc;
  run_cases({test}, proc, scratch.path());
  const auto dir = scratch.path() / "case-7";
  REQUIRE(proc.loads.size() == 1);
  CHECK(proc.loads[0] == dir / "schema.rng");
  CHECK(proc.resources.at("x") == "one");
  CHECK(proc.resources.at("sub/y") == "two");
  CHECK_FALSE(fs::exists(dir / "sub"));
}

TEST_CASE("a file that cannot be written is an error", "[relaxng][runner]") {
  scratch_directory scratch;
  write_file(scratch.path() / "blocked", "a file, not a directory");
  CHECK_THROWS_AS(
      run_cases({correct_case()}, fake_processor(), scratch.path() / "blocked"),
      std::runtime_error);
}
