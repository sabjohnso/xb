// Laws of the text of the program that checks generated code
// (program_source.hpp).  The tests do not use a compiler, except the
// build test in program_build_test.cpp.

#include "program_source.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>
#include <vector>

using namespace xb::xsts;

namespace {

  // The value of a C++ narrow string literal that string_literal writes.
  // It reads the escapes that string_literal writes: a backslash before a
  // quote or a backslash, and a backslash with three octal digits.
  std::string
  value_of(const std::string& literal) {
    std::string value;
    for (std::size_t i = 1; i + 1 < literal.size(); ++i) {
      if (literal[i] != '\\') {
        value += literal[i];
      } else if (literal[i + 1] >= '0' && literal[i + 1] <= '7') {
        value +=
            static_cast<char>(std::stoi(literal.substr(i + 1, 3), nullptr, 8));
        i += 3;
      } else {
        value += literal[i + 1];
        ++i;
      }
    }
    return value;
  }

  // Text with the characters that need an escape, and bytes above 0x7f.
  rc::Gen<std::string>
  gen_escape_text() {
    return rc::gen::exec([] {
      std::string text;
      const auto length = *rc::gen::inRange(0, 16);
      for (int i = 0; i < length; ++i)
        text += *rc::gen::oneOf(
            rc::gen::element<char>('"', '\\', '\n', '\r', '\t', '\0', '\x01',
                                   '\x1f', '\x7f', 'a', '0', '7', '?', '\'',
                                   '\xc3', '\xa9'),
            rc::gen::arbitrary<char>());
      return text;
    });
  }

  root_binding
  binding(const std::string& local) {
    return {"urn:" + local, local, "ns::" + local, "read_" + local + "(reader)",
            "write_" + local + "(writer, value);"};
  }

  bool
  contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
  }

} // namespace

TEST_CASE("The literal of a text has its value, on one line",
          "[xsts][program_source]") {
  CHECK(rc::check([] {
    const auto text = *gen_escape_text();
    const auto literal = string_literal(text);
    RC_ASSERT(literal.front() == '"');
    RC_ASSERT(literal.back() == '"');
    RC_ASSERT(value_of(literal) == text);
    for (const char c : literal) {
      const auto byte = static_cast<unsigned char>(c);
      RC_ASSERT(byte >= 0x20);
      RC_ASSERT(byte != 0x7f);
    }
    // A quote inside the literal always has a backslash before it, and
    // the backslashes before it are an odd number.
    for (std::size_t i = 1; i + 1 < literal.size(); ++i) {
      if (literal[i] == '"') {
        std::size_t slashes = 0;
        while (slashes < i && literal[i - 1 - slashes] == '\\')
          ++slashes;
        RC_ASSERT(slashes % 2 == 1U);
      }
    }
  }));
}

TEST_CASE("The literal of each escape-sensitive character is exact",
          "[xsts][program_source]") {
  CHECK(string_literal("") == "\"\"");
  CHECK(string_literal("a\"b") == "\"a\\\"b\"");
  CHECK(string_literal("a\\b") == "\"a\\\\b\"");
  CHECK(string_literal("a\nb") == "\"a\\012b\"");
  CHECK(string_literal(std::string("a\0b", 3)) == "\"a\\000b\"");
  CHECK(string_literal("\x7f") == "\"\\177\"");
  CHECK(string_literal("\xc3\xa9") == "\"\xc3\xa9\"");
  // A digit after an octal escape is not part of it: the escape has
  // three digits.
  CHECK(string_literal("\x01"
                       "1") == "\"\\0011\"");
}

TEST_CASE("The program includes each header and has one block for each "
          "binding, in order",
          "[xsts][program_source]") {
  const auto source =
      program_source({"a.hpp", "b.hpp"}, {binding("one"), binding("two")});
  CHECK(source.find("#include \"a.hpp\"\n") <
        source.find("#include \"b.hpp\"\n"));
  CHECK(source.find("#include \"b.hpp\"\n") < source.find("int main("));
  CHECK(source.find("xb::qname(\"urn:one\", \"one\")") <
        source.find("xb::qname(\"urn:two\", \"two\")"));
  for (const auto* local : {"one", "two"}) {
    CHECK(contains(source, std::string("const ns::") + local +
                               " value = read_" + local + "(reader);"));
    CHECK(contains(source, std::string("write_") + local + "(writer, value);"));
  }
  CHECK(source.find("write_two") < source.find("no binding for the root"));
}

TEST_CASE("The program has the exit statuses of the constants",
          "[xsts][program_source]") {
  const auto source = program_source({}, {binding("x")});
  CHECK(contains(source, "return " + std::to_string(program_exit_usage) + ";"));
  CHECK(contains(source,
                 "return " + std::to_string(program_exit_no_binding) + ";"));
  CHECK(contains(source,
                 "return " + std::to_string(program_exit_exception) + ";"));
  CHECK(
      contains(source, "return " + std::to_string(program_exit_unequal) + ";"));
}

TEST_CASE("The program source does not depend on the binding names for its "
          "frame",
          "[xsts][program_source]") {
  CHECK(rc::check([](const std::vector<std::string>& names) {
    std::vector<root_binding> bindings;
    for (const auto& name : names)
      bindings.push_back(binding(name));
    const auto source = program_source({}, bindings);
    const auto empty = program_source({}, {});
    // The frame of the empty program is in each program, and the blocks
    // are between its two parts.
    const auto split = empty.find("    std::cerr << \"no binding");
    RC_ASSERT(split != std::string::npos);
    RC_ASSERT(source.compare(0, split, empty, 0, split) == 0);
    RC_ASSERT(source.compare(source.size() - (empty.size() - split),
                             empty.size() - split, empty, split,
                             empty.size() - split) == 0);
  }));
}
