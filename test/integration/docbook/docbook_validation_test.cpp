// Validation of DocBook 5.0 documents.
//
// The schema is RELAX NG.  The test translates it to a schema_set, as the
// code generator does.  The samples come from the sample document generator.
// Each mutant of a sample has one defect.

#include "../validation_support.hpp"

#include "../schema_loading.hpp"

#include <xb/expat_reader.hpp>
#include <xb/rng_parser.hpp>
#include <xb/rng_pattern.hpp>
#include <xb/rng_simplify.hpp>
#include <xb/rng_translator.hpp>
#include <xb/schema_set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb;
  const std::string docbook_ns = "http://docbook.org/ns/docbook";

  // The element names come from the start choice of DocBook 5.0.
  const std::vector<std::string> roots = {"para", "book", "article", "section"};

  const integration::loaded_schemas&
  docbook() {
    static const integration::loaded_schemas loaded([] {
      using namespace xb::rng;
      expat_reader reader(integration::read_text_file(
          fs::path(XB_TEST_STRINGIFY(XB_DOCBOOK_SCHEMA_DIR)) / "docbook.rng"));
      rng_xml_parser parser;
      auto set = rng_translate(rng_simplify(parser.parse(reader)));
      set.resolve();
      return set;
    }());
    return loaded;
  }

} // namespace

TEST_CASE("DocBook grammar compiles", "[docbook][integration][validation]") {
  CHECK_NOTHROW(docbook());
}

TEST_CASE("DocBook declares only start elements as document roots",
          "[docbook][integration][validation]") {
  const auto& [schemas, grammar] = docbook();
  for (const auto& name : roots) {
    CAPTURE(name);
    CHECK(schemas.find_element({docbook_ns, name}) != nullptr);
  }
  integration::check_tree_and_mutants(
      grammar, {{docbook_ns, "para"}, {}, {}, "Hello", {}});
  for (const std::string name : {"title", "col", "colgroup", "tr"}) {
    CAPTURE(name);
    CHECK(schemas.find_element({docbook_ns, name}) == nullptr);
    auto errors = integration::errors_of(grammar, "<" + name + " xmlns='" +
                                                      docbook_ns + "'/>");
    REQUIRE(!errors.empty());
    CHECK(errors.front().message == "The element is not declared.");
  }
}
