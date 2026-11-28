// Laws of the expectations file (expectations.hpp).

#include "expectations.hpp"

#include "xsts_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace xb::xsts;
using namespace xb::xsts::testing;

namespace {

  // The message of the exception that parse_expectations throws, or "".
  std::string
  parse_error(const std::string& text) {
    try {
      parse_expectations(text);
      return "";
    } catch (const std::invalid_argument& e) { return e.what(); }
  }

  bool
  format_throws(const expectations& entries) {
    try {
      format_expectations(entries);
      return false;
    } catch (const std::invalid_argument&) { return true; }
  }

} // namespace

TEST_CASE("An expectations file reads back from its text",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    const auto entries = *gen_expectations();
    RC_ASSERT(parse_expectations(format_expectations(entries)) == entries);
  }));
}

TEST_CASE("An expectations file without the last line feed reads the same",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    const auto entries = *gen_expectations();
    auto text = format_expectations(entries);
    text.pop_back();
    RC_ASSERT(parse_expectations(text) == entries);
  }));
}

TEST_CASE("An expectations file with CRLF line ends reads the same",
          "[xsts][expectations]") {
  CHECK(parse_expectations("# c\r\na\tinvalid\tr\r\nb\tvalid\t\r\n") ==
        expectations{{"a", {verdict::invalid, "r"}},
                     {"b", {verdict::valid, ""}}});
}

TEST_CASE("The text of an expectations file is exact", "[xsts][expectations]") {
  const expectations entries = {{"b", {verdict::valid, "r2"}},
                                {"a", {verdict::not_checked, "r1"}}};
  CHECK(format_expectations(entries) ==
        "# Tests of the W3C XML Schema Test Suite that xb fails.\n"
        "# Each line: <test id> TAB <verdict of xb> TAB <reason>.\n"
        "# xb_xsts --write-expectations writes this file.  Edit only the\n"
        "# reasons.\n"
        "a\tnot_checked\tr1\n"
        "b\tvalid\tr2\n");
}

TEST_CASE("The file does not depend on the order of the results",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto previous = *gen_expectations_for(results);
    const auto reordered = shuffled(results);
    RC_ASSERT(format_expectations(expectations_from(reordered, previous)) ==
              format_expectations(expectations_from(results, previous)));
  }));
}

TEST_CASE("An id or a reason that is not valid cannot be written",
          "[xsts][expectations]") {
  for (const auto& id : {"", "#a", "a\tb", "a\nb", "a\rb"})
    CHECK(format_throws({{id, {verdict::invalid, "r"}}}));
  for (const auto& reason : {"a\tb", "a\nb", "a\rb"})
    CHECK(format_throws({{"a", {verdict::invalid, reason}}}));
}

TEST_CASE("Comments and empty lines have no effect", "[xsts][expectations]") {
  CHECK(parse_expectations("# comment\n\na\tinvalid\tr\n# end\n") ==
        expectations{{"a", {verdict::invalid, "r"}}});
  CHECK(parse_expectations("").empty());
}

TEST_CASE("Each kind of bad line gives its line number",
          "[xsts][expectations]") {
  CHECK(parse_error("a\tinvalid\n") ==
        "expectations file, line 1: a line must have three fields with tabs "
        "between");
  CHECK(parse_error("# c\na\tinvalid\tr\textra\n") ==
        "expectations file, line 2: a line must have three fields with tabs "
        "between");
  CHECK(parse_error("\n\n\tinvalid\tr") ==
        "expectations file, line 3: the id is empty");
  CHECK(parse_error("a\tmaybe\tr\n") ==
        "expectations file, line 1: unknown verdict \"maybe\"");
  CHECK(parse_error("a\tvalid\tr\n# c\na\tinvalid\tr\n") ==
        "expectations file, line 3: the id \"a\" is given two times");
}

TEST_CASE("Comments and empty lines count in the line number",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    // Comments and empty lines, and at most one good entry for the id "a".
    auto before = *rc::gen::container<std::vector<std::string>>(
        rc::gen::element<std::string>("", "# comment"));
    const bool has_a = *rc::gen::arbitrary<bool>();
    if (has_a)
      before.insert(before.begin() +
                        *rc::gen::inRange<std::ptrdiff_t>(0, before.size() + 1),
                    "a\tvalid\tr");
    // A bad line: two fields, an unknown verdict, an empty id, or (when
    // "a" is in the file) the id "a" again.
    std::vector<std::string> bad_lines = {"b\tvalid", "b\tmaybe\tr",
                                          "\tvalid\tr"};
    if (has_a) bad_lines.push_back("a\tinvalid\tr");
    const auto bad = *rc::gen::elementOf(bad_lines);
    std::string text;
    for (const auto& line : before)
      text += line + '\n';
    text += bad + '\n';
    const auto message = parse_error(text);
    RC_ASSERT(message.rfind("expectations file, line " +
                                std::to_string(before.size() + 1) + ": ",
                            0) == 0U);
  }));
}

TEST_CASE("Expectations from results hold exactly the failures",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto previous = *gen_expectations_for(results);
    const auto entries = expectations_from(results, previous);
    std::size_t failures = 0;
    for (const auto& r : results) {
      if (r.passed()) {
        RC_ASSERT(entries.count(r.id) == 0U);
      } else {
        ++failures;
        const auto old = previous.find(r.id);
        const auto reason = old == previous.end()
                                ? std::string(untriaged_reason)
                                : old->second.reason;
        const known_failure entry{r.actual, reason};
        RC_ASSERT(entries.at(r.id) == entry);
      }
    }
    RC_ASSERT(entries.size() == failures);
  }));
}

TEST_CASE("To make the expectations again does not change them",
          "[xsts][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto once =
        expectations_from(results, *gen_expectations_for(results));
    RC_ASSERT(expectations_from(results, once) == once);
  }));
}
