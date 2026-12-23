#include <expat.h>
#include <xb/expat_reader.hpp>
#ifdef XB_COMPARE_LIBXML2
#include <libxml/parser.h>
#endif
#include <catch2/catch_test_macros.hpp>
#include <iostream>
#include <optional>

// XML 1.0 Fifth Edition, 2.3 [4], [4a]. A rejection of a newly legal
// character is a measured gap. Rewriting an accepted name is a failure.
namespace {
  using name = std::optional<std::string>;

  name
  xb_name(const std::string& xml) {
    try {
      xb::expat_reader r(xml);
      REQUIRE(r.read());
      return r.name().local_name();
    } catch (const xb::schema_input_error&) { return {}; }
  }
#ifdef XB_COMPARE_LIBXML2
  name
  other_name(const std::string& xml) {
    auto* doc = xmlReadMemory(
        xml.data(), static_cast<int>(xml.size()), nullptr, nullptr,
        XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!doc) return {};
    std::string result(
        reinterpret_cast<const char*>(xmlDocGetRootElement(doc)->name));
    xmlFreeDoc(doc);
    return result;
  }
#endif
  void
  probe(const std::string& version, name (*read)(const std::string&),
        bool require_all) {
    INFO(version);
    std::cout << version << '\n';
    CHECK(read("<a/>") == "a");

    // Use code points in diagnostics since some of the names are invisible.
    struct sample {
      const char* text;
      const char* code;
    };

    constexpr sample legal[] = {
        {"\u0370", "U+0370"},      {"\u037d", "U+037D"},
        {"\u037f", "U+037F"},      {"\u200c", "U+200C"},
        {"\u200d", "U+200D"},      {"\U00010000", "U+10000"},
        {"\U000effff", "U+EFFFF"}, {"a\u203f", "U+203F"},
        {"a\u2040", "U+2040"},     {"a\u036f", "U+036F"}};
    for (auto [n, code] : legal) {
      CAPTURE(code);
      const auto parsed = read(std::string("<") + n + "/>");
      if (parsed || require_all)
        CHECK(parsed == n);
      else
        std::cout << "unsupported name character " << code << '\n';
    }
    for (const std::string n :
         {"\u036f", "\u037e", "\u200b", "\u200e", "\U000f0000", "\u203f",
          "a\u203e", "a\u2041", "a\u037e"}) {
      CAPTURE(n);
      CHECK_FALSE(read("<" + n + "/>").has_value());
    }
  }
} // namespace

TEST_CASE(
    "XML fifth edition names preserve identity and reject adjacent gaps") {
  probe(XML_ExpatVersion(), xb_name, false);
#ifdef XB_COMPARE_LIBXML2
  probe(std::string("libxml2 ") + xmlParserVersion, other_name, true);
#endif
}
