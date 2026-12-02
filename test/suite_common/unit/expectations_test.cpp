// Laws of the expectations file (suite/expectations.hpp).  The three suite
// drivers use this code, so this is the only set of tests for it.

#include "suite/expectations.hpp"

#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace xb::suite;
using namespace xb::suite::testing;

namespace {

  const std::string header = "# header line one\n# header line two\n";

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
      format_expectations(entries, header);
      return false;
    } catch (const std::invalid_argument&) { return true; }
  }

  // The text with each line feed replaced by a carriage return and a line
  // feed.
  std::string
  with_crlf(const std::string& text) {
    std::string out;
    for (const char c : text) {
      if (c == '\n') out += '\r';
      out += c;
    }
    return out;
  }

} // namespace

TEST_CASE("An expectations file reads back from its text",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto entries = *gen_expectations();
    RC_ASSERT(parse_expectations(format_expectations(entries, header)) ==
              entries);
  }));
}

TEST_CASE("An expectations file without the last line feed reads the same",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto entries = *gen_expectations();
    auto text = format_expectations(entries, header);
    text.pop_back();
    RC_ASSERT(parse_expectations(text) == entries);
  }));
}

TEST_CASE("An expectations file with CRLF line ends reads the same",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto entries = *gen_expectations();
    const auto text = format_expectations(entries, header);
    RC_ASSERT(parse_expectations(with_crlf(text)) == entries);
    // Without the last line end, too.
    auto cut = with_crlf(text);
    cut.erase(cut.size() - 2);
    RC_ASSERT(parse_expectations(cut) == entries);
  }));
  CHECK(parse_expectations("# c\r\na\tinvalid\tr\r\nb\tvalid\t\r\n") ==
        expectations{{"a", {verdict::invalid, "r"}},
                     {"b", {verdict::valid, ""}}});
}

TEST_CASE("The text of an expectations file is exact",
          "[suite][expectations]") {
  const expectations entries = {{"b", {verdict::valid, "r2"}},
                                {"a", {verdict::not_checked, "r1"}}};
  CHECK(format_expectations(entries, "# h\n") == "# h\n"
                                                 "a\tnot_checked\tr1\n"
                                                 "b\tvalid\tr2\n");
}

TEST_CASE("The file does not depend on the order of the results",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto previous = *gen_expectations_for(results);
    const auto reordered = shuffled(results);
    RC_ASSERT(
        format_expectations(expectations_from(reordered, previous), header) ==
        format_expectations(expectations_from(results, previous), header));
  }));
}

TEST_CASE("An id or a reason that is not valid cannot be written",
          "[suite][expectations]") {
  for (const auto& id : {"", "#a", "a\tb", "a\nb", "a\rb"})
    CHECK(format_throws({{id, {verdict::invalid, "r"}}}));
  for (const auto& reason : {"a\tb", "a\nb", "a\rb"})
    CHECK(format_throws({{"a", {verdict::invalid, reason}}}));
}

TEST_CASE("Comments and empty lines have no effect", "[suite][expectations]") {
  CHECK(parse_expectations("# comment\n\na\tinvalid\tr\n# end\n") ==
        expectations{{"a", {verdict::invalid, "r"}}});
  CHECK(parse_expectations("").empty());
}

TEST_CASE("Each kind of bad line gives its line number",
          "[suite][expectations]") {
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
          "[suite][expectations]") {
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
          "[suite][expectations]") {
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
        const bool keep =
            old != previous.end() && !is_untriaged(old->second.reason);
        const auto reason =
            keep ? old->second.reason : untriaged_reason_of(r.detail);
        const known_failure entry{r.actual, reason};
        RC_ASSERT(entries.at(r.id) == entry);
      }
    }
    RC_ASSERT(entries.size() == failures);
  }));
}

TEST_CASE("The reason of a new failure gives the first line of its detail",
          "[suite][expectations]") {
  CHECK(untriaged_reason_of("") == "untriaged");
  CHECK(untriaged_reason_of("load failed\nsecond line") ==
        "untriaged: load failed");
  CHECK(untriaged_reason_of("a\tb\rc") == "untriaged: a b");
  const auto long_reason = untriaged_reason_of(std::string(1000, 'x'));
  CHECK(long_reason.size() ==
        std::string("untriaged: ").size() + max_detail_in_reason);
  CHECK(is_untriaged(untriaged_reason_of("x")));
  CHECK(is_untriaged("untriaged"));
  CHECK_FALSE(is_untriaged("issue 47: list types"));
  // A reason that a person wrote can start with the same word.
  CHECK_FALSE(is_untriaged("untriaged-by-design"));
  CHECK_FALSE(is_untriaged("untriagedX"));
}

TEST_CASE("A new entry gets the first line of the detail as its reason",
          "[suite][expectations]") {
  const test_result failed{"t", verdict::valid, verdict::invalid,
                           "first line\nsecond line"};
  CHECK(expectations_from({failed}, {}).at("t") ==
        known_failure{verdict::invalid, "untriaged: first line"});
}

TEST_CASE("The cut of a long detail keeps whole UTF-8 characters",
          "[suite][expectations]") {
  // 199 ASCII bytes, then a two-byte character across the limit of 200.
  const auto reason = untriaged_reason_of(
      std::string(max_detail_in_reason - 1, 'a') + "\xc3\xa9" + "tail");
  CHECK(reason == "untriaged: " + std::string(max_detail_in_reason - 1, 'a'));
}

TEST_CASE("Each reason from a detail is untriaged and has a bounded length",
          "[suite][expectations]") {
  CHECK(rc::check([](const std::string& detail) {
    const auto reason = untriaged_reason_of(detail);
    RC_ASSERT(is_untriaged(reason));
    RC_ASSERT(reason.size() <=
              std::string("untriaged: ").size() + max_detail_in_reason);
  }));
}

TEST_CASE("A reason that a person wrote stays when the file is written again",
          "[suite][expectations]") {
  CHECK(rc::check([](const std::string& suffix) {
    const auto human = "untriaged" + std::string("-") + suffix;
    const test_result failed{"t", verdict::valid, verdict::invalid, "detail"};
    const expectations previous{{"t", {verdict::invalid, human}}};
    RC_ASSERT(expectations_from({failed}, previous).at("t").reason == human);
  }));
}

TEST_CASE("Each reason from a detail can be written and read back",
          "[suite][expectations]") {
  CHECK(rc::check([](const std::string& detail) {
    const expectations entries{
        {"t", {verdict::invalid, untriaged_reason_of(detail)}}};
    RC_ASSERT(parse_expectations(format_expectations(entries, header)) ==
              entries);
  }));
}

TEST_CASE("To make the expectations again does not change them",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto once =
        expectations_from(results, *gen_expectations_for(results));
    RC_ASSERT(expectations_from(results, once) == once);
  }));
}

TEST_CASE("To write the file and read it again does not change the entries "
          "of the next run",
          "[suite][expectations]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto written = expectations_from(results, {});
    const auto read = parse_expectations(format_expectations(written, header));
    RC_ASSERT(expectations_from(results, read) == written);
  }));
}
