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

  bool
  ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) ==
               0;
  }

  // Known defect of the sample document generator (doc_generator): it
  // writes an empty text for a field whose type is a complex type with
  // simple content that extends another complex type (the UBL amount, date,
  // quantity and identifier types).  It also leaves out the attributes of
  // the base type.  This function writes the missing values.  The test
  // "the sample of the generator needs the repair" shows that the repair is
  // needed.  Remove the repair when the generator is fixed.
  void
  repair_empty_leaves(integration::xml_node& node) {
    if (node.children.empty() && node.text.empty()) {
      const auto& name = node.name.local_name();
      if (ends_with(name, "Amount")) {
        node.text = "1.00";
        node.attributes.emplace_back(qname{"", "currencyID"}, "EUR");
      } else if (ends_with(name, "Date")) {
        node.text = "2000-01-01";
      } else if (ends_with(name, "Quantity")) {
        node.text = "1";
      } else if (name == "ID") {
        node.text = "A1";
      }
    }
    for (auto& child : node.children)
      repair_empty_leaves(child);
  }

  integration::xml_node
  repaired_sample(const schema_set& schemas, const qname& element) {
    auto tree = integration::sample_tree(schemas, element);
    repair_empty_leaves(tree);
    return tree;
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
      integration::check_tree_and_mutants(grammar,
                                          repaired_sample(schemas, element));
    }
  }
}

TEST_CASE("UBL: the sample of the generator needs the repair",
          "[ubl][integration][validation]") {
  const auto& [schemas, grammar] = ubl();
  const auto raw = integration::sample_tree(schemas, roots.front());
  CHECK(!integration::errors_of(grammar, integration::serialize(raw)).empty());
}
