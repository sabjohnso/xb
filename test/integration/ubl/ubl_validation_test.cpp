// Validation of UBL 2.1 documents.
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

  const std::string invoice_ns =
      "urn:oasis:names:specification:ubl:schema:xsd:Invoice-2";
  const std::string cac_ns = "urn:oasis:names:specification:ubl:schema:xsd:"
                             "CommonAggregateComponents-2";

  // The Invoice schema is the only main document in the tree.  The other
  // roots are global elements of the common aggregate components.
  const std::vector<qname> roots = {
      {invoice_ns, "Invoice"}, {cac_ns, "Party"},    {cac_ns, "InvoiceLine"},
      {cac_ns, "Delivery"},    {cac_ns, "TaxTotal"}, {cac_ns, "PaymentMeans"}};

  const integration::loaded_schemas&
  ubl() {
    static const integration::loaded_schemas loaded(
        integration::load_schema_set(
            {fs::path(XB_TEST_STRINGIFY(XB_UBL_SCHEMA_DIR)) / "maindoc" /
             "UBL-Invoice-2.1.xsd"}));
    return loaded;
  }

} // namespace

TEST_CASE("UBL grammar compiles", "[ubl][integration][validation]") {
  CHECK_NOTHROW(ubl());
}

TEST_CASE("UBL samples are valid and their mutants are not",
          "[ubl][integration][validation]") {
  const auto& [schemas, grammar] = ubl();
  for (const auto& element : roots) {
    DYNAMIC_SECTION(element.local_name()) {
      REQUIRE(schemas.find_element(element) != nullptr);
      integration::check_sample_and_mutants(grammar, schemas, element);
    }
  }
}
