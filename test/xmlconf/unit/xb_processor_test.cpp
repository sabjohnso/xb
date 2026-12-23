// Behavior of the processor that uses xb (xb_processor.hpp).

#include "xb_processor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace {

  using namespace xb::xmlconf_suite;

  const fixtures denied;

  input
  document(std::string text) {
    return {std::move(text), {}, denied};
  }

  const std::string dtd = "<!ELEMENT doc (item+)>\n<!ELEMENT item (#PCDATA)>\n";

} // namespace

TEST_CASE("a well-formed document is accepted", "[xmlconf][xb-processor]") {
  const auto outcome =
      xb_processor().check_well_formed(document("<a><b/></a>"));
  CHECK(outcome.result == verdict::valid);
  CHECK(outcome.detail.empty());
}

TEST_CASE("a document that is not well-formed is refused with a message",
          "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().check_well_formed(document("<a>"));
  CHECK(outcome.result == verdict::invalid);
  CHECK_FALSE(outcome.detail.empty());
}

TEST_CASE("a document that follows the DTD is valid",
          "[xmlconf][xb-processor]") {
  const auto outcome = xb_processor().validate(
      dtd, document("<doc><item>a</item><item>b</item></doc>"));
  CHECK(outcome.result == verdict::valid);
}

TEST_CASE("a document that breaks the DTD is invalid, with a message",
          "[xmlconf][xb-processor]") {
  const auto outcome =
      xb_processor().validate(dtd, document("<doc><other/></doc>"));
  CHECK(outcome.result == verdict::invalid);
  CHECK_FALSE(outcome.detail.empty());
}

TEST_CASE("a document that xb cannot read is not checked for the DTD",
          "[xmlconf][xb-processor]") {
  // The test documents of the validity tests are well-formed.  A refusal is
  // a limit of the reader, and must not count as the verdict invalid.
  const auto outcome = xb_processor().validate(dtd, document("<doc>"));
  CHECK(outcome.result == verdict::not_checked);
  CHECK(outcome.detail.rfind("cannot read the document", 0) == 0);
}

TEST_CASE("a DTD that xb cannot read is not checked",
          "[xmlconf][xb-processor]") {
  const auto outcome =
      xb_processor().validate("<!ELEMENT doc (item", document("<doc/>"));
  CHECK(outcome.result == verdict::not_checked);
  CHECK(outcome.detail.rfind("cannot read the DTD", 0) == 0);
}

TEST_CASE("external access is unchecked by default, never a syntax failure") {
  const auto outcome = xb_processor().check_well_formed(
      document("<!DOCTYPE doc [<!ENTITY x SYSTEM 'secret'>]><doc>&x;</doc>"));
  CHECK(outcome.result == verdict::not_checked);
}

TEST_CASE("suite escaping, attribute order, defaults, replacement text and "
          "line ends") {
  const auto doc =
      document("<!DOCTYPE a [<!ATTLIST a z CDATA 'default'><!ENTITY x "
               "'A&amp;B'>]><a b='&#9;'>\r\n&x;\r&#13;&quot;</a>");
  CHECK(xb_processor()
            .compare_output(
                doc,
                "<a b=\"&#9;\" z=\"default\">&#10;A&amp;B&#10;&#13;&quot;</a>",
                false)
            .result == verdict::valid);
}

TEST_CASE("third form drops only element-content whitespace and adds unparsed "
          "declarations") {
  const auto doc = document(
      "<!DOCTYPE a [<!ELEMENT a (b)><!ELEMENT b (#PCDATA)><!NOTATION n SYSTEM "
      "'img'><!ENTITY pic SYSTEM 'p' NDATA n>]><a> <b> </b> </a>");
  CHECK(
      xb_processor()
          .compare_output(doc,
                          "<!DOCTYPE a [\n<!NOTATION n SYSTEM 'img'>\n<!ENTITY "
                          "pic SYSTEM 'p' NDATA n>\n]>\n<a><b> </b></a>",
                          true)
          .result == verdict::valid);
}

TEST_CASE("preserve PIs between text runs and lexical qualified names") {
  const auto doc = document("<x:a xmlns:x='urn:a'>a<?pi?>b</x:a>");
  CHECK(
      xb_processor()
          .compare_output(doc, "<x:a xmlns:x=\"urn:a\">a<?pi ?>b</x:a>", false)
          .result == verdict::valid);
}

TEST_CASE("a PI in the internal subset precedes notation declarations") {
  const auto doc =
      document("<!DOCTYPE a [<!NOTATION note SYSTEM 's'><?sound data?>]><a/>");
  CHECK(xb_processor()
            .compare_output(doc,
                            "<?sound data?><!DOCTYPE a [\n<!NOTATION note "
                            "SYSTEM 's'>\n]>\n<a></a>",
                            false)
            .result == verdict::valid);
}
