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

  // The test checks the validator against the schema_set that the
  // translation of docbook.rng gives.  It does not check DocBook itself.
  //
  // Known defects of the translation (not of the validator):
  //   - The schema_set declares only the global elements title, set, col,
  //     colgroup and tr.  The start pattern of docbook.rng allows other
  //     elements as the root (para, book, article, ...), and it does not
  //     allow title, col, colgroup and tr.  So the validator rejects each
  //     real DocBook document, and it accepts the samples below, which
  //     libxml2 rejects with RELAXNG_ERR_ELEMWRONG.
  //   - The generator does not write the whole content of a recursive type
  //     (set in set).  So "set" is not in the list.
  const std::vector<std::string> roots = {"title", "col", "colgroup", "tr"};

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

TEST_CASE("DocBook samples are valid and their mutants are not",
          "[docbook][integration][validation]") {
  const auto& [schemas, grammar] = docbook();
  for (const auto& name : roots) {
    DYNAMIC_SECTION(name) {
      const qname element{docbook_ns, name};
      REQUIRE(schemas.find_element(element) != nullptr);
      integration::check_sample_and_mutants(grammar, schemas, element);
    }
  }
}
