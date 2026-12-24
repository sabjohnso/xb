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

TEST_CASE(
    "DTD validity pairs distinguish declaration and instance constraints") {
  auto check = [](const std::string& declarations, const std::string& xml,
                  verdict expected) {
    auto outcome = xb_processor{}.validate(
        declarations, document("<!DOCTYPE r [" + declarations + "]>" + xml));
    INFO(declarations << xml << outcome.detail);
    CHECK(outcome.result == expected);
  };
  const std::string any = "<!ELEMENT r ANY>";
  for (auto bad :
       {"<!ELEMENT r EMPTY>", "<!ATTLIST r a ID #IMPLIED b ID #IMPLIED>",
        "<!ATTLIST r a ID 'x'>", "<!ATTLIST r a (x|x) #IMPLIED>",
        "<!ATTLIST r a NOTATION (n) #IMPLIED>",
        "<!NOTATION n SYSTEM 's'><!NOTATION n SYSTEM 't'>",
        "<!ENTITY x SYSTEM 's' NDATA n>",
        "<!ATTLIST r xml:space CDATA #IMPLIED>"}) {
    check(any + bad, "<r/>", verdict::invalid);
  }
  check(any + "<!NOTATION n SYSTEM 's'><!ENTITY x SYSTEM 's' NDATA n>"
              "<!ATTLIST r a NOTATION (n) #IMPLIED b ID #IMPLIED xml:space "
              "(preserve|default) #IMPLIED>",
        "<r a='n' b='x'/>", verdict::valid);
  for (auto type : {"IDREF", "IDREFS", "NMTOKEN", "NMTOKENS", "ENTITY",
                    "ENTITIES", "(x|y)"}) {
    auto prefix = any +
                  "<!NOTATION n SYSTEM 's'><!ENTITY x SYSTEM 's' NDATA "
                  "n><!ATTLIST r id ID #IMPLIED a " +
                  type;
    check(prefix + " 'bad!'>", "<r id='x' a='x'/>", verdict::invalid);
    check(prefix + " 'x'>", "<r id='x' a='x'/>", verdict::valid);
  }
  for (auto model : {"(a|b)*", "(#PCDATA|a|b)*", "ANY"}) {
    auto decl = std::string("<!ELEMENT r ") + model +
                "><!ELEMENT a EMPTY><!ELEMENT b EMPTY>";
    check(decl, "<r/>", verdict::valid);
    check(decl, "<r><b/><a/><b/></r>", verdict::valid);
    check(decl, "<r><c/></r>", verdict::invalid);
  }
  auto mixed = std::string(
      "<!ELEMENT r (#PCDATA|r)*><!ATTLIST r xml:lang CDATA #FIXED '&#97;'>");
  check(mixed, "<r>hi<r/>there</r>", verdict::valid);
  check(mixed, "<r xml:lang='b'/>", verdict::invalid);
  check("<!ELEMENT r (#PCDATA|r|r)*>", "<r/>", verdict::invalid);
  for (auto text : {" ", "<!--a-->", "<?x y?>", "&e;", "<![CDATA[]]>"}) {
    check("<!ELEMENT r EMPTY><!ENTITY e ''>",
          std::string("<r>") + text + "</r>", verdict::invalid);
    check(any + "<!ENTITY e ''>", std::string("<r>") + text + "</r>",
          verdict::valid);
  }
  auto ids = any + "<!ATTLIST r id ID #IMPLIED refs IDREFS #IMPLIED>";
  check(ids, "<r refs='a b'><r id='a'/><r id='b'/></r>", verdict::valid);
  check(ids, "<r refs='a b'><r id='a'/></r>", verdict::invalid);
  check(ids, "<r id='a'><r id='a'/></r>", verdict::invalid);
  check(any + "<!ELEMENT x EMPTY>", "<x/>", verdict::invalid);
  check(any + "<!ATTLIST r n NMTOKENS #IMPLIED>", "<r n='x&#9;y'/>",
        verdict::invalid);
  check(any + "<!ATTLIST r n NMTOKENS #IMPLIED>", "<r n='x y'/>",
        verdict::valid);
}

TEST_CASE("element content distinguishes literal spaces from character "
          "references and CDATA") {
  for (auto text : {" ", "&#32;", "<![CDATA[ ]]>", "<!--x-->", "<?x?>"}) {
    const std::string subset = "<!ELEMENT r (r*)>";
    auto result = xb_processor{}.validate(
        subset, document("<!DOCTYPE r [" + subset + "]><r>" + text + "</r>"));
    CAPTURE(text);
    CHECK(result.result == ((std::string_view(text) == "&#32;" ||
                             std::string_view(text) == "<![CDATA[ ]]>")
                                ? verdict::invalid
                                : verdict::valid));
  }
}

TEST_CASE("Syntax and namespace errors cannot satisfy declaration validity "
          "failures") {
  for (auto text : {"<r>", "<r p:x='1'/>"}) {
    CHECK(xb_processor{}
              .validate("<!ELEMENT r EMPTY><!ELEMENT r ANY>", document(text))
              .result == verdict::not_checked);
  }
}

TEST_CASE("ENTITY, ENTITIES and NOTATION use the declared sets") {
  const std::string base =
      "<!ELEMENT r ANY><!NOTATION n SYSTEM 'n'><!NOTATION other SYSTEM 's'>"
      "<!ENTITY x SYSTEM 'x' NDATA n><!ENTITY y SYSTEM 'y'>";
  auto check = [&](std::string type, std::string value, verdict expected) {
    const auto subset = base + "<!ATTLIST r a " + type + " #REQUIRED>";
    const auto xml = "<!DOCTYPE r [" + subset + "]><r a='" + value + "'/>";
    auto result = xb_processor{}.validate(subset, document(xml));
    CAPTURE(type, value, result.detail);
    CHECK(result.result == expected);
  };
  check("ENTITY", "x", verdict::valid);
  check("ENTITY", "y", verdict::invalid);
  check("ENTITIES", "x x", verdict::valid);
  check("ENTITIES", "x missing", verdict::invalid);
  check("NOTATION (n)", "n", verdict::valid);
  check("NOTATION (n)", "other", verdict::invalid);
  check("NOTATION (n|other)", "n", verdict::valid);
  check("NOTATION (n|missing)", "n", verdict::invalid);
  check("NOTATION (n|n)", "n", verdict::invalid);
}

TEST_CASE(
    "NOTATION defaults must be legal even when the document overrides them") {
  for (auto value : {"n", "other"}) {
    const auto subset = std::string("<!ELEMENT r ANY><!NOTATION n SYSTEM 'n'>"
                                    "<!ATTLIST r a NOTATION (n) '") +
                        value + "'>";
    auto result = xb_processor{}.validate(
        subset, document("<!DOCTYPE r [" + subset + "]><r a='n'/>"));
    CHECK(result.result ==
          (std::string_view(value) == "n" ? verdict::valid : verdict::invalid));
  }
}
