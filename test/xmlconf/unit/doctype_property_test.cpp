// Properties of find_doctype and merge_external_subset (doctype.hpp) on
// generated documents: prefixes with comments and processing instructions
// that hold "<!DOCTYPE", "]>" and ">", and internal subsets with quoted
// strings, comments and processing instructions that hold "]" and ">".

#include "doctype.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <optional>
#include <string>
#include <vector>

namespace {

  using namespace xb::xmlconf_suite;

  // -- Generators -----------------------------------------------------------

  // Text from the pieces, without a part that the caller forbids.
  std::string
  text_from(const std::vector<std::string>& pieces,
            const std::vector<std::string>& forbidden, bool forbid_end,
            const std::string& end_char) {
    return *rc::gen::suchThat(rc::gen::exec([&] {
                                std::string text;
                                const auto count = *rc::gen::inRange(0, 6);
                                for (int i = 0; i < count; ++i)
                                  text += *rc::gen::elementOf(pieces);
                                return text;
                              }),
                              [&](const std::string& text) {
                                for (const auto& f : forbidden)
                                  if (text.find(f) != std::string::npos)
                                    return false;
                                return !(forbid_end && !text.empty() &&
                                         text.substr(text.size() - 1) ==
                                             end_char);
                              });
  }

  std::string
  comment_body() {
    return text_from({"a", " ", "<!DOCTYPE", "]>", "]", ">", "<", "-", "?"},
                     {"-->"}, true, "-");
  }

  std::string
  instruction_body() {
    return text_from({"x", " ", "<!DOCTYPE", "]>", "]", ">", "?", "'", "\""},
                     {"?>"}, true, "?");
  }

  std::string
  double_quoted_body() {
    return text_from({"a", "]>", "]", ">", "<!--", "'", " ", "<?"}, {"\""},
                     false, "");
  }

  std::string
  single_quoted_body() {
    return text_from({"a", "]>", "]", ">", "<!--", "\"", " ", "<?"}, {"'"},
                     false, "");
  }

  std::string
  white_space() {
    return *rc::gen::element<std::string>("", " ", "\n", "\r\n\t");
  }

  // Comments, instructions and white space, as they can come before the
  // DOCTYPE.  The text can hold "<!DOCTYPE".
  std::string
  gen_prefix() {
    std::string prefix = *rc::gen::element<std::string>("", "\xEF\xBB\xBF");
    const auto count = *rc::gen::inRange(0, 4);
    for (int i = 0; i < count; ++i) {
      prefix += white_space();
      if (*rc::gen::arbitrary<bool>()) {
        prefix += "<!--" + comment_body() + "-->";
      } else {
        prefix += "<?pi " + instruction_body() + "?>";
      }
    }
    return prefix + white_space();
  }

  // The text of an internal or external subset.
  std::string
  gen_subset() {
    std::string subset;
    const auto count = *rc::gen::inRange(0, 5);
    for (int i = 0; i < count; ++i) {
      subset += white_space();
      switch (*rc::gen::inRange(0, 5)) {
        case 0:
          subset += "<!ELEMENT e" + std::to_string(i) + " EMPTY>";
          break;
        case 1:
          subset += "<!ENTITY n \"" + double_quoted_body() + "\">";
          break;
        case 2:
          subset += "<!ENTITY m '" + single_quoted_body() + "'>";
          break;
        case 3:
          subset += "<!--" + comment_body() + "-->";
          break;
        default:
          subset += "<?pi " + instruction_body() + "?>";
          break;
      }
    }
    return subset;
  }

  struct generated_doctype {
    std::string root;
    std::optional<std::string> public_id;
    std::optional<std::string> system_id;
    std::optional<std::string> subset; ///< The text inside the brackets.
    std::string text;                  ///< "<!DOCTYPE" to ">".
  };

  generated_doctype
  gen_doctype() {
    generated_doctype d;
    d.root = *rc::gen::element<std::string>("doc", "a:b", "x1", "R");
    d.text = "<!DOCTYPE " + d.root;
    switch (*rc::gen::inRange(0, 3)) {
      case 1:
        d.system_id = *rc::gen::element<std::string>("a.dtd", "dir/b.dtd");
        d.text += " SYSTEM \"" + *d.system_id + "\"";
        break;
      case 2:
        d.public_id = *rc::gen::element<std::string>("-//X//EN", "pub id");
        d.system_id = *rc::gen::element<std::string>("c.dtd", "s");
        d.text += " PUBLIC '" + *d.public_id + "' \"" + *d.system_id + "\"";
        break;
      default:
        break;
    }
    if (*rc::gen::arbitrary<bool>()) {
      d.subset = gen_subset();
      d.text += white_space() + "[" + *d.subset + "]";
    }
    d.text += white_space() + ">";
    return d;
  }

  // The text after the DOCTYPE: the root element, and comments that hold
  // "<!DOCTYPE" and "]>".
  std::string
  gen_suffix(const std::string& root) {
    std::string suffix = white_space();
    if (*rc::gen::arbitrary<bool>())
      suffix += "<!--" + comment_body() + "-->" + white_space();
    return suffix + "<" + root + "/>" +
           *rc::gen::element<std::string>("", "\n", "<!-- ]> -->");
  }

  struct generated_document {
    std::string prefix;
    generated_doctype doctype;
    std::string suffix;
    std::string text;
  };

  generated_document
  gen_document() {
    generated_document d;
    d.prefix = gen_prefix();
    d.doctype = gen_doctype();
    d.suffix = gen_suffix(d.doctype.root);
    d.text = d.prefix + d.doctype.text + d.suffix;
    return d;
  }

} // namespace

TEST_CASE("find_doctype gives the offsets, the root, the identifiers and the "
          "subset of a generated document",
          "[xmlconf][doctype][property]") {
  CHECK(rc::check([] {
    const auto d = gen_document();
    const auto found = find_doctype(d.text);
    RC_ASSERT(found.has_value());
    RC_ASSERT(found->begin == d.prefix.size());
    RC_ASSERT(found->end == d.prefix.size() + d.doctype.text.size());
    RC_ASSERT(d.text.substr(found->begin, found->end - found->begin) ==
              d.doctype.text);
    RC_ASSERT(found->root == d.doctype.root);
    RC_ASSERT(found->public_id == d.doctype.public_id);
    RC_ASSERT(found->system_id == d.doctype.system_id);
    RC_ASSERT(found->internal_subset == d.doctype.subset.value_or(""));
  }));
}

TEST_CASE("merging keeps the text outside the DOCTYPE, and the merged "
          "document has the same root and no external identifier",
          "[xmlconf][doctype][property]") {
  CHECK(rc::check([] {
    const auto d = gen_document();
    const auto found = find_doctype(d.text);
    RC_ASSERT(found.has_value());
    const auto external = gen_subset();
    const auto merged = merge_external_subset(d.text, *found, external);
    RC_ASSERT(merged.substr(0, found->begin) == d.prefix);
    RC_ASSERT(merged.size() >= d.suffix.size());
    RC_ASSERT(merged.substr(merged.size() - d.suffix.size()) == d.suffix);

    const auto again = find_doctype(merged);
    RC_ASSERT(again.has_value());
    RC_ASSERT(again->root == found->root);
    RC_ASSERT_FALSE(again->system_id.has_value());
    RC_ASSERT_FALSE(again->public_id.has_value());
    RC_ASSERT(again->begin == found->begin);
    RC_ASSERT(again->internal_subset == merged_subset(*found, external));
    RC_ASSERT(merged.substr(again->end) == d.suffix);
  }));
}

TEST_CASE("an external subset with a byte order mark and a text declaration "
          "is merged without them",
          "[xmlconf][doctype][property]") {
  CHECK(rc::check([] {
    const auto d = gen_document();
    const auto found = find_doctype(d.text);
    RC_ASSERT(found.has_value());
    const auto body = gen_subset();
    const auto external = *rc::gen::element<std::string>("", "\xEF\xBB\xBF") +
                          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" + body;
    const auto merged = merge_external_subset(d.text, *found, external);
    const auto again = find_doctype(merged);
    RC_ASSERT(again.has_value());
    RC_ASSERT(again->internal_subset ==
              d.doctype.subset.value_or("") + "\n" + body);
  }));
}

TEST_CASE("a prefix that ends inside the DOCTYPE has no doctype, and the "
          "function does not use the text after the end",
          "[xmlconf][doctype][property]") {
  CHECK(rc::check([] {
    const auto d = gen_document();
    const auto found = find_doctype(d.text);
    RC_ASSERT(found.has_value());
    // A cut at each offset of the DOCTYPE, but the offset after it.
    const auto cut = *rc::gen::inRange(found->begin + 1, found->end);
    // The text after the cut is the text that would end the DOCTYPE, if the
    // function read it.
    const auto padded = d.text.substr(0, cut) + "]>>\"'-->?>" + d.suffix;
    RC_ASSERT_FALSE(
        find_doctype(std::string_view(padded).substr(0, cut)).has_value());
    // The same prefix, without the padding.
    RC_ASSERT_FALSE(find_doctype(d.text.substr(0, cut)).has_value());
  }));
}

TEST_CASE("each proper prefix of a small document that ends inside the "
          "DOCTYPE has no doctype",
          "[xmlconf][doctype][property]") {
  const std::string document =
      "<?x ]> ?><!-- <!DOCTYPE --><!DOCTYPE doc PUBLIC 'p' \"s\" "
      "[<!ENTITY e \"]>\"><!-- ]> --><?pi ]> ?><!ENTITY f ']'>]>"
      "<doc/>";
  const auto found = find_doctype(document);
  REQUIRE(found.has_value());
  for (std::size_t cut = found->begin + 1; cut < found->end; ++cut) {
    INFO(cut);
    CHECK_FALSE(find_doctype(document.substr(0, cut)).has_value());
  }
  CHECK(find_doctype(document.substr(0, found->end)).has_value());
}

TEST_CASE("a document without a DOCTYPE has no doctype, with any prefix",
          "[xmlconf][doctype][property]") {
  CHECK(rc::check([] {
    const auto prefix = gen_prefix();
    const auto text = prefix + "<root/>" + "<!-- <!DOCTYPE x [ ]> -->";
    RC_ASSERT_FALSE(find_doctype(text).has_value());
  }));
}
