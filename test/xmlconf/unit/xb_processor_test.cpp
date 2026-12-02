// Behavior of the processor that uses xb (xb_processor.hpp).

#include "xb_processor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

  using namespace xb::xmlconf_suite;

  const std::string dtd = "<!ELEMENT doc (item+)>\n<!ELEMENT item (#PCDATA)>\n";

} // namespace

TEST_CASE("a well-formed document is accepted", "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().check_well_formed("<a><b/></a>");
  CHECK(outcome.result == verdict::valid);
  CHECK(outcome.detail.empty());
}

TEST_CASE("a document that is not well-formed is refused with a message",
          "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().check_well_formed("<a>");
  CHECK(outcome.result == verdict::invalid);
  CHECK_FALSE(outcome.detail.empty());
}

TEST_CASE("a document that follows the DTD is valid",
          "[xmlconf][xb-processor]") {
  const auto outcome =
      xb_processor().validate(dtd, "<doc><item>a</item><item>b</item></doc>");
  CHECK(outcome.result == verdict::valid);
}

TEST_CASE("a document that breaks the DTD is invalid, with a message",
          "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().validate(dtd, "<doc><other/></doc>");
  CHECK(outcome.result == verdict::invalid);
  CHECK_FALSE(outcome.detail.empty());
}

TEST_CASE("a document that xb cannot read is not checked for the DTD",
          "[xmlconf][xb-processor]") {
  // The test documents of the validity tests are well-formed.  A refusal is
  // a limit of the reader, and must not count as the verdict invalid.
  const auto outcome = xb_processor().validate(dtd, "<doc>");
  CHECK(outcome.result == verdict::not_checked);
  CHECK(outcome.detail.rfind("cannot read the document", 0) == 0);
}

TEST_CASE("a DTD that xb cannot read is not checked",
          "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().validate("<!ELEMENT doc (item", "<doc/>");
  CHECK(outcome.result == verdict::not_checked);
  CHECK(outcome.detail.rfind("cannot read the DTD", 0) == 0);
}
