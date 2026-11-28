// Verdicts of the xb processor (xb_processor.hpp) on small fixture files.

#include "xb_processor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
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

  load_outcome
  load(const std::vector<std::string>& files) {
    std::vector<fs::path> paths;
    for (const auto& f : files)
      paths.push_back(data(f));
    return xb_processor().load(paths);
  }

} // namespace

TEST_CASE("The configuration of xb is exactly an XSD 1.1 processor",
          "[xsts][xb_processor]") {
  const auto config = xb_configuration();
  CHECK(config.supported_tokens == std::set<std::string>{"1.1"});
  CHECK(config.runnable_statuses ==
        std::set<std::string>{"accepted", "stable"});
}

TEST_CASE("A schema with an include cycle, an import on disk and an import "
          "of a URL loads",
          "[xsts][xb_processor]") {
  const auto loaded = load({"root.xsd"});
  INFO(loaded.outcome.detail);
  CHECK(loaded.outcome.result == verdict::valid);
  CHECK(loaded.schema != nullptr);
}

TEST_CASE("The documents of a schema test load as one schema",
          "[xsts][xb_processor]") {
  CHECK(load({"uses-other.xsd"}).outcome.result == verdict::invalid);
  CHECK(load({"uses-other.xsd", "other.xsd"}).outcome.result == verdict::valid);
}

TEST_CASE("A schema that does not compile is invalid, with the reason",
          "[xsts][xb_processor]") {
  const auto unresolved = load({"unresolved.xsd"});
  CHECK(unresolved.outcome.result == verdict::invalid);
  CHECK(unresolved.outcome.detail ==
        "schema_set: unresolved type reference ':missing'");
  CHECK(unresolved.schema == nullptr);

  const auto broken = load({"not-well-formed.xsd"});
  CHECK(broken.outcome.result == verdict::invalid);
  CHECK(broken.outcome.detail == "XML parse error at line 3: no element found");
  CHECK(broken.schema == nullptr);
}

TEST_CASE("A schema document of the test that cannot be read is not checked",
          "[xsts][xb_processor]") {
  const auto loaded = load({"no-such-file.xsd"});
  CHECK(loaded.outcome.result == verdict::not_checked);
  CHECK(loaded.outcome.detail ==
        "cannot read " + data("no-such-file.xsd").string());
  CHECK(loaded.schema == nullptr);
}

TEST_CASE("An include that does not resolve is ignored",
          "[xsts][xb_processor]") {
  const auto loaded = load({"missing-include.xsd"});
  INFO(loaded.outcome.detail);
  CHECK(loaded.outcome.result == verdict::valid);
}

TEST_CASE("A schema loads exactly when its verdict is valid",
          "[xsts][xb_processor]") {
  for (const auto* file :
       {"root.xsd", "included.xsd", "other.xsd", "uses-other.xsd",
        "unresolved.xsd", "not-well-formed.xsd", "missing-include.xsd",
        "no-such-file.xsd", "valid.xml"}) {
    INFO(file);
    const auto loaded = load({file});
    CHECK((loaded.schema != nullptr) ==
          (loaded.outcome.result == verdict::valid));
  }
}

TEST_CASE("Instance documents get the verdict of check_document",
          "[xsts][xb_processor]") {
  const auto loaded = load({"root.xsd"});
  REQUIRE(loaded.schema != nullptr);
  const auto valid = loaded.schema->check(data("valid.xml"));
  CHECK(valid.result == verdict::valid);
  CHECK(valid.detail.empty());

  const auto invalid = loaded.schema->check(data("invalid.xml"));
  CHECK(invalid.result == verdict::invalid);
  CHECK(invalid.detail == data("invalid.xml").string() +
                              ":2:34: /{urn:root}root/{urn:root}item[1]: "
                              "Invalid value: The text is not an integer.");

  const auto broken = loaded.schema->check(data("not-well-formed.xml"));
  CHECK(broken.result == verdict::invalid);
  CHECK(broken.detail ==
        "not well-formed: XML parse error at line 3: no element found");

  const auto missing = loaded.schema->check(data("no-such-file.xml"));
  CHECK(missing.result == verdict::not_checked);
  CHECK(missing.detail == "cannot read " + data("no-such-file.xml").string());
}
