// Laws of the command-line arguments (arguments.hpp).

#include "arguments.hpp"

#include "xsts_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>
#include <variant>
#include <vector>

using namespace xb::xsts;

namespace {

  // The arguments that give `options`, in a random order.
  std::vector<std::string>
  render(const driver_options& options) {
    std::vector<std::vector<std::string>> parts = {
        {"--suite", options.suite.string()},
        {"--contributor", options.contributor},
        {"--expectations", options.expectations.string()},
    };
    if (options.write_expectations) parts.push_back({"--write-expectations"});
    std::vector<std::string> arguments;
    for (const auto& part : xb::xsts::testing::shuffled(parts))
      arguments.insert(arguments.end(), part.begin(), part.end());
    return arguments;
  }

  rc::Gen<std::string>
  gen_value() {
    return rc::gen::suchThat(
        rc::gen::arbitrary<std::string>(),
        [](const std::string& s) { return s.rfind("--", 0) != 0; });
  }

  std::string
  message_of(const std::vector<std::string>& arguments) {
    const auto parsed = parse_arguments(arguments);
    const auto* message = std::get_if<std::string>(&parsed);
    return message == nullptr ? std::string() : *message;
  }

} // namespace

TEST_CASE("The arguments of a set of options read back as the options",
          "[xsts][arguments]") {
  CHECK(rc::check([] {
    driver_options options;
    options.suite = *gen_value();
    options.contributor = *gen_value();
    options.expectations = *gen_value();
    options.write_expectations = *rc::gen::arbitrary<bool>();
    const auto parsed = parse_arguments(render(options));
    RC_ASSERT(std::holds_alternative<driver_options>(parsed));
    RC_ASSERT(std::get<driver_options>(parsed) == options);
  }));
}

TEST_CASE("Bad arguments give a message that names the problem",
          "[xsts][arguments]") {
  CHECK(message_of({}) ==
        "--suite, --contributor and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--contributor", "c"}) ==
        "--suite, --contributor and --expectations are necessary");
  CHECK(message_of({"--suite", "s", "--contributor", "c", "--expectations"}) ==
        "--expectations needs a value");
  CHECK(message_of({"--suite", "--contributor", "c", "--expectations", "e"}) ==
        "--suite needs a value");
  CHECK(message_of({"--suite", "s", "--contributor", "c", "--expectations", "e",
                    "--x"}) == "unknown argument --x");
  CHECK(message_of({"--suite", "a", "--suite", "b", "--contributor", "c",
                    "--expectations", "e"}) == "--suite is given two times");
}

TEST_CASE("The usage text names each flag", "[xsts][arguments]") {
  const auto text = usage();
  for (const auto* flag :
       {"--suite", "--contributor", "--expectations", "--write-expectations"})
    CHECK(text.find(flag) != std::string::npos);
}
