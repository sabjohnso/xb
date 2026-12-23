// Validation of documents in the language of XMLSchema.xsd (the schema for
// schemas).
//
// Each mutant of a sample has one defect.

#include "../validation_support.hpp"

#include "../schema_loading.hpp"

#include <xb/schema_set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb;

  const std::string xs_ns = "http://www.w3.org/2001/XMLSchema";

  // XMLSchema.xsd imports xml.xsd with a URL, so the test names both files.
  const integration::loaded_schemas&
  xsd() {
    static const integration::loaded_schemas loaded([] {
      const fs::path dir = XB_TEST_STRINGIFY(XB_XSD_SCHEMA_DIR);
      return integration::load_schema_set(
          {dir / "xml.xsd", dir / "XMLSchema.xsd"});
    }());
    return loaded;
  }

  struct fixture {
    std::string file;
    integration::mutation_options options;
  };

  // The anyAttribute of each type allows attributes in other namespaces.  An
  // optional child can be removed without an error.
  const std::vector<fixture> fixtures = {
      {"key.xml", {true, false}},
      {"simple-type-list.xml", {true, false}},
      {"sequence-occurs.xml", {false, false}},
      {"schema.xml", {false, false}},
  };

  std::string
  read_fixture(const std::string& file) {
    return integration::read_text_file(
        fs::path(XB_TEST_STRINGIFY(XB_XSD_SCHEMA_DIR)) / "samples" / file);
  }

} // namespace

TEST_CASE("XSD grammar compiles", "[xsd][integration][validation]") {
  CHECK_NOTHROW(xsd());
}

TEST_CASE("XSD samples are valid and their mutants are not",
          "[xsd][integration][validation]") {
  const auto& grammar = xsd().grammar;
  for (const auto& f : fixtures) {
    DYNAMIC_SECTION(f.file) {
      const auto tree = integration::parse_tree(
          read_fixture(f.file), {{"xs", "http://www.w3.org/2001/XMLSchema"}});
      integration::check_tree_and_mutants(grammar, tree, f.options);
    }
  }
}

TEST_CASE("XSD sample generation resolves the schema declaration",
          "[xsd][integration][validation]") {
  const auto& [schemas, grammar] = xsd();
  const auto tree = integration::sample_tree(schemas, qname{xs_ns, "schema"});
  CHECK(tree.name == qname{xs_ns, "schema"});
  CHECK(tree.text.empty());
  CHECK(integration::errors_of(grammar, integration::serialize(tree)).empty());
}
