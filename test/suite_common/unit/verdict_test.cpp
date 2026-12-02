// Laws of the verdict text form (suite/verdict.hpp).

#include "suite/verdict.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <cctype>
#include <string>
#include <vector>

using namespace xb::suite;

namespace {

  const std::vector<std::string> names = {"valid", "invalid", "not_checked"};

  bool
  is_name(const std::string& text) {
    return text == "valid" || text == "invalid" || text == "not_checked";
  }

  // Each text at distance one from a name: one character removed, one of
  // a few characters inserted at each position, or the case of one letter
  // changed.
  std::vector<std::string>
  near_misses() {
    std::vector<std::string> texts;
    for (const auto& name : names) {
      for (std::size_t at = 0; at < name.size(); ++at) {
        texts.push_back(std::string(name).erase(at, 1));
        auto upper = name;
        upper[at] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(upper[at])));
        if (upper != name) texts.push_back(upper);
      }
      for (std::size_t at = 0; at <= name.size(); ++at)
        for (const char c : {' ', '\t', '\n', 's', 'v', '\0'})
          texts.push_back(std::string(name).insert(at, 1, c));
    }
    return texts;
  }

} // namespace

TEST_CASE("A verdict reads back from its text", "[suite][verdict]") {
  for (const auto v : {verdict::valid, verdict::invalid, verdict::not_checked})
    CHECK(verdict_from_string(to_string(v)) == v);
}

TEST_CASE("Each verdict has its own name", "[suite][verdict]") {
  CHECK(to_string(verdict::valid) == "valid");
  CHECK(to_string(verdict::invalid) == "invalid");
  CHECK(to_string(verdict::not_checked) == "not_checked");
}

TEST_CASE("A text near a verdict name is not a verdict", "[suite][verdict]") {
  for (const auto& text : near_misses()) {
    INFO(text);
    CHECK_FALSE(verdict_from_string(text).has_value());
  }
}

TEST_CASE("Other text is not a verdict", "[suite][verdict]") {
  CHECK(rc::check([](const std::string& text) {
    RC_PRE(!is_name(text));
    RC_ASSERT(!verdict_from_string(text).has_value());
  }));
}
