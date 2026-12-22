// Laws of the shared schema load (schema_loader.hpp) on the fixture files.

#include "schema_loader.hpp"

#include "suite/file_io.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#ifndef XB_XSTS_TEST_DATA_DIR
#error "XB_XSTS_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xsts;

  fs::path
  data(const std::string& file) {
    return fs::path(XB_XSTS_TEST_DATA_DIR) / file;
  }

  class marker_schema final : public loaded_schema {
  public:
    check_outcome
    check(const fs::path&) const override {
      return {verdict::valid, ""};
    }
  };

  // The outcome that a build function gives for a schema that compiles.
  load_outcome
  built(compiled_documents&) {
    return {{verdict::valid, ""}, std::make_unique<marker_schema>()};
  }

} // namespace

TEST_CASE("The documents of a schema compile to a grammar",
          "[xsts][schema_loader]") {
  CHECK_NOTHROW(compile_documents({data("root.xsd")}));
}

TEST_CASE("A schema that compiles gives the outcome of the build function",
          "[xsts][schema_loader]") {
  bool called = false;
  const auto outcome =
      guarded_load({data("root.xsd")}, [&](compiled_documents& compiled) {
        called = true;
        return built(compiled);
      });
  CHECK(called);
  CHECK(outcome.outcome.result == verdict::valid);
  CHECK(outcome.schema != nullptr);
}

TEST_CASE("A document that cannot be read is not checked, and the build "
          "function does not run",
          "[xsts][schema_loader]") {
  bool called = false;
  const auto outcome = guarded_load({data("no-such-file.xsd")},
                                    [&](compiled_documents& compiled) {
                                      called = true;
                                      return built(compiled);
                                    });
  CHECK_FALSE(called);
  CHECK(outcome.outcome.result == verdict::not_checked);
  CHECK(outcome.outcome.detail ==
        xb::suite::unreadable_message(data("no-such-file.xsd")));
  CHECK(outcome.schema == nullptr);
}

TEST_CASE("A schema that xb refuses is invalid, with the whole message by "
          "default",
          "[xsts][schema_loader]") {
  for (const auto* file : {"not-well-formed.xsd", "unresolved.xsd"}) {
    INFO(file);
    std::string message;
    try {
      compile_documents({data(file)});
    } catch (const std::exception& e) { message = e.what(); }
    REQUIRE_FALSE(message.empty());
    const auto outcome = guarded_load({data(file)}, built);
    CHECK(outcome.outcome.result == verdict::invalid);
    CHECK(outcome.outcome.detail == message);
    CHECK(outcome.schema == nullptr);
  }
}

TEST_CASE("The caller gives the detail of a failure", "[xsts][schema_loader]") {
  const auto outcome =
      guarded_load({data("unresolved.xsd")}, built, [](const std::exception&) {
        return std::string("our detail");
      });
  CHECK(outcome.outcome.result == verdict::invalid);
  CHECK(outcome.outcome.detail == "our detail");
}

TEST_CASE("Unexpected build failures propagate", "[xsts][schema_loader]") {
  const auto bug = [](compiled_documents&) -> load_outcome {
    throw std::runtime_error("build failed");
  };
  CHECK_THROWS_AS(guarded_load({data("root.xsd")}, bug), std::runtime_error);
}

TEST_CASE("The guarded load follows its laws on random document lists",
          "[xsts][schema_loader]") {
  // Indices 0 and 1 are fixtures that compile (each at most one time, in a
  // random order).  Indices 2 to 4 are paths of files that do not exist.
  const std::vector<std::string> names = {"root.xsd", "codegen-ok.xsd",
                                          "missing-a.xsd", "missing-b.xsd",
                                          "missing-c.xsd"};
  CHECK(rc::check([&] {
    const auto picks = *rc::gen::unique<std::vector<int>>(
        rc::gen::inRange(0, static_cast<int>(names.size())));
    std::vector<fs::path> documents;
    bool any_missing = false;
    for (const int pick : picks) {
      documents.push_back(data(names[static_cast<std::size_t>(pick)]));
      any_missing = any_missing || pick >= 2;
    }
    const auto build_throws = *rc::gen::arbitrary<bool>();
    const auto result = *rc::gen::element(verdict::valid, verdict::invalid,
                                          verdict::not_checked);
    const auto build_detail = *rc::gen::element<std::string>("", "d", "a b");
    const auto custom_detail = *rc::gen::arbitrary<bool>();

    bool build_ran = false;
    const auto build = [&](compiled_documents&) -> load_outcome {
      build_ran = true;
      if (build_throws) throw std::invalid_argument("build threw");
      load_outcome outcome{{result, build_detail}, nullptr};
      if (result == verdict::valid)
        outcome.schema = std::make_unique<marker_schema>();
      return outcome;
    };
    const auto describe = [](const std::exception& e) {
      return std::string("detail: ") + e.what();
    };
    const auto outcome = custom_detail
                             ? guarded_load(documents, build, describe)
                             : guarded_load(documents, build);

    if (any_missing) {
      RC_ASSERT_FALSE(build_ran);
      RC_ASSERT(outcome.outcome.result == verdict::not_checked);
      RC_ASSERT(outcome.schema == nullptr);
    } else if (build_throws) {
      RC_ASSERT(outcome.outcome.result == verdict::invalid);
      RC_ASSERT(outcome.outcome.detail ==
                (custom_detail ? "detail: build threw" : "build threw"));
      RC_ASSERT(outcome.schema == nullptr);
    } else {
      RC_ASSERT(build_ran);
      RC_ASSERT(outcome.outcome.result == result);
      RC_ASSERT(outcome.outcome.detail == build_detail);
    }
    RC_ASSERT((outcome.schema == nullptr) ==
              (outcome.outcome.result != verdict::valid));
  }));
}

TEST_CASE("The detail of an unreadable file does not use the failure detail",
          "[xsts][schema_loader]") {
  const auto outcome = guarded_load(
      {data("no-such-file.xsd")}, built,
      [](const std::exception&) { return std::string("not used"); });
  CHECK(outcome.outcome.detail != "not used");
}

TEST_CASE("Unsupported XSD never satisfies either validity expectation",
          "[xsts][schema_loader]") {
  const auto result = guarded_load({data("unsupported.xsd")}, built);
  REQUIRE(result.outcome.result == verdict::not_checked);
  CHECK(result.outcome.detail.starts_with("unsupported schema: "));
  CHECK_FALSE(result.schema);
  for (const auto expected : {verdict::valid, verdict::invalid}) {
    const xb::suite::test_result row{
        "unsupported", expected, result.outcome.result, result.outcome.detail};
    CHECK_FALSE(row.passed());
  }
}
