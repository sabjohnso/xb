// Laws of the command-line flags (suite/flags.hpp).

#include "suite/flags.hpp"

#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>
#include <variant>
#include <vector>

using namespace xb::suite;
using namespace xb::suite::testing;

namespace {

  const flag_spec spec{{"--suite", "--part", "--expectations"}, {"--jobs"}};

  rc::Gen<std::string>
  gen_value() {
    return rc::gen::suchThat(
        rc::gen::arbitrary<std::string>(),
        [](const std::string& s) { return s.rfind("--", 0) != 0; });
  }

  std::string
  message_of(const std::vector<std::string>& arguments) {
    const auto parsed = parse_flags(arguments, spec);
    const auto* message = std::get_if<std::string>(&parsed);
    return message == nullptr ? std::string() : *message;
  }

  // The arguments, in a random order of the flags.
  std::vector<std::string>
  in_random_order(const std::vector<std::string>& arguments) {
    std::vector<std::vector<std::string>> parts;
    for (const auto& argument : arguments) {
      if (argument.rfind("--", 0) == 0 || parts.empty()) {
        parts.push_back({argument});
      } else {
        parts.back().push_back(argument);
      }
    }
    std::vector<std::string> out;
    for (const auto& part : shuffled(parts))
      out.insert(out.end(), part.begin(), part.end());
    return out;
  }

} // namespace

TEST_CASE("The flags of a set of values read back", "[suite][flags]") {
  CHECK(rc::check([] {
    parsed_flags expected;
    for (const auto* flag : {"--suite", "--part", "--expectations"})
      expected.values[flag] = *gen_value();
    if (*rc::gen::arbitrary<bool>()) expected.values["--jobs"] = *gen_value();
    expected.write_expectations = *rc::gen::arbitrary<bool>();
    const auto arguments = in_random_order(
        render_flags(spec, expected.values, expected.write_expectations));
    const auto parsed = parse_flags(arguments, spec);
    RC_ASSERT(std::holds_alternative<parsed_flags>(parsed));
    RC_ASSERT(std::get<parsed_flags>(parsed) == expected);
  }));
}

TEST_CASE("Bad arguments give a message that names the problem",
          "[suite][flags]") {
  CHECK(message_of({}) == "--suite, --part and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--part", "c"}) ==
        "--suite, --part and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--part", "c", "--expectations"}) ==
        "--expectations needs a value");
  CHECK(message_of({"--suite", "--part", "c", "--expectations", "e"}) ==
        "--suite needs a value");
  CHECK(message_of({"--suite", "s", "--part", "c", "--expectations", "e",
                    "--x"}) == "unknown argument --x");
  CHECK(message_of({"--suite", "a", "--suite", "b", "--part", "c",
                    "--expectations", "e"}) == "--suite is given two times");
  CHECK(message_of({"--suite", "s", "--part", "c", "--expectations", "e",
                    "--jobs"}) == "--jobs needs a value");
}

TEST_CASE("The missing flags are named in the order of the specification",
          "[suite][flags]") {
  CHECK(message_of({"--jobs", "2"}) ==
        "--suite, --part and --expectations are necessary");
  CHECK(std::get<std::string>(parse_flags({}, flag_spec{{"--a", "--b"}, {}})) ==
        "--a and --b are necessary");
}

TEST_CASE("A switch has no value", "[suite][flags]") {
  const auto parsed = parse_flags({"--write-expectations", "--suite", "s",
                                   "--part", "p", "--expectations", "e"},
                                  spec);
  REQUIRE(std::holds_alternative<parsed_flags>(parsed));
  CHECK(std::get<parsed_flags>(parsed).write_expectations);
}
