// Validation of FIXML 5.0 SP2 documents.
//
// The samples come from the sample document generator (the function behind
// "xb sample-doc").  Each mutant of a sample has one defect.

#include "../validation_support.hpp"

#include "../schema_loading.hpp"

#include <xb/schema_set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb;

  const std::string fixml_ns = "http://www.fixprotocol.org/FIXML-5-0-SP2";

  const integration::loaded_schemas&
  fixml() {
    static const integration::loaded_schemas loaded(
        integration::load_schema_set(
            {fs::path(XB_TEST_STRINGIFY(XB_FIXML_SCHEMA_DIR)) /
             "fixml-main-5-0-SP2.xsd"}));
    return loaded;
  }

  const std::vector<std::string> message_elements = {
      "Order", "ExecRpt", "OrdCxlRej", "Quot", "Adv", "News", "UserReq"};

  // The generator picks the first member of the substitution group Message
  // for the root.  That member is IOI, and the generator writes a value for
  // its attribute Qty that is not valid.  So the test puts a generated Order
  // in the root.
  integration::xml_node
  fixml_with_order(const schema_set& schemas) {
    integration::xml_node root;
    root.name = qname{fixml_ns, "FIXML"};
    root.children.push_back(
        integration::sample_tree(schemas, qname{fixml_ns, "Order"}));
    return root;
  }

} // namespace

TEST_CASE("FIXML grammar compiles", "[fixml][integration][validation]") {
  CHECK_NOTHROW(fixml());
}

TEST_CASE("FIXML samples are valid and their mutants are not",
          "[fixml][integration][validation]") {
  const auto& [schemas, grammar] = fixml();
  for (const auto& name : message_elements) {
    DYNAMIC_SECTION(name) {
      const qname element{fixml_ns, name};
      REQUIRE(schemas.find_element(element) != nullptr);
      integration::check_sample_and_mutants(grammar, schemas, element);
    }
  }
}

TEST_CASE("FIXML root with a message is valid and its mutants are not",
          "[fixml][integration][validation]") {
  const auto& [schemas, grammar] = fixml();
  integration::check_tree_and_mutants(grammar, fixml_with_order(schemas));
}
