// Laws of the toolchain and of the compile command (toolchain.hpp), and of
// the toolchain of the CMake build (codegen_toolchain.hpp).

#include "toolchain.hpp"

#include "codegen_toolchain.hpp"

#include "subprocess.hpp"
#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"
#include "word_generator.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

using namespace xb::xsts;
using xb::suite::testing::scratch_directory;
using xb::xsts::testing::gen_word;

namespace {

  toolchain
  sample() {
    toolchain tools;
    tools.compiler = "/usr/bin/c++";
    tools.include_dir = "/inc dir";
    tools.library_file = "/lib/libxb it's.a";
    tools.compile_time_limit = 5;
    return tools;
  }

} // namespace

TEST_CASE("The compile command quotes each word, also the extra flags",
          "[xsts][toolchain]") {
  auto tools = sample();
  tools.extra_flags = {"-DNAME=a b", "-O$HOME", "-fx;rm"};
  tools.link_libraries = {"-lexpat"};
  CHECK(compile_command(tools, "/tmp/d d") ==
        "timeout 5 '/usr/bin/c++' '-std=c++20' '-O0' '-DNAME=a b' '-O$HOME' "
        "'-fx;rm' '-I/tmp/d d' '-I/inc dir' '-o' '/tmp/d d/program' "
        "'/tmp/d d/main.cpp' '/lib/libxb it'\\''s.a' '-lexpat' > "
        "'/tmp/d d/compile.log' 2>&1");
}

TEST_CASE("The language standard and the link libraries are the fields of the "
          "toolchain",
          "[xsts][toolchain]") {
  auto tools = sample();
  tools.language_standard = "c++23";
  tools.link_libraries = {"/usr/lib/libexpat.so", "/usr/lib/libre2.so"};
  CHECK(compile_command(tools, "/d") ==
        "timeout 5 '/usr/bin/c++' '-std=c++23' '-O0' '-I/d' '-I/inc dir' '-o' "
        "'/d/program' '/d/main.cpp' '/lib/libxb it'\\''s.a' "
        "'/usr/lib/libexpat.so' '/usr/lib/libre2.so' > '/d/compile.log' 2>&1");
}

TEST_CASE("A toolchain without link libraries links nothing more than the "
          "library of xb",
          "[xsts][toolchain]") {
  const auto command = compile_command(sample(), "/d");
  CHECK(command.find("-lexpat") == std::string::npos);
  CHECK(command.find("'/lib/libxb it'\\''s.a' > ") != std::string::npos);
}

TEST_CASE("The toolchain of the CMake build has the standard of xb and the "
          "library of expat",
          "[xsts][toolchain]") {
  const auto tools = build_toolchain();
  CHECK(tools.language_standard.rfind("c++", 0) == 0U);
  CHECK(tools.language_standard.size() > 3U);
  const auto has_expat =
      std::any_of(tools.link_libraries.begin(), tools.link_libraries.end(),
                  [](const std::string& library) {
                    return library.find("expat") != std::string::npos;
                  });
  CHECK(has_expat);
}

namespace {

  // The words that the shell finds in the part of a compile command before
  // the redirect and after "timeout <seconds> ": a POSIX shell runs printf
  // with them, and printf writes each one followed by a NUL byte.
  std::vector<std::string>
  shell_split(const std::string& command, const toolchain& tools,
              const std::filesystem::path& directory,
              const scratch_directory& scratch) {
    const auto head =
        "timeout " + std::to_string(tools.compile_time_limit) + " ";
    const auto tail =
        " > " + shell_quote((directory / "compile.log").string()) + " 2>&1";
    RC_ASSERT(command.rfind(head, 0) == 0U);
    RC_ASSERT(command.size() >= head.size() + tail.size());
    RC_ASSERT(
        command.compare(command.size() - tail.size(), tail.size(), tail) == 0);
    const auto words =
        command.substr(head.size(), command.size() - head.size() - tail.size());
    const auto out = scratch.path() / "split.out";
    run_command("printf '%s\\0' " + words + " > " + shell_quote(out.string()));
    std::vector<std::string> split;
    std::string current;
    for (const char c : xb::suite::read_file(out)) {
      if (c == '\0') {
        split.push_back(current);
        current.clear();
      } else {
        current += c;
      }
    }
    return split;
  }

  std::vector<std::string>
  gen_words() {
    return *rc::gen::container<std::vector<std::string>>(gen_word());
  }

} // namespace

TEST_CASE("A shell splits the compile command into exactly the words of the "
          "toolchain, in order",
          "[xsts][toolchain]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    toolchain tools;
    tools.compiler = *gen_word();
    tools.include_dir = "/" + *gen_word();
    tools.library_file = "/" + *gen_word();
    tools.language_standard = *gen_word();
    tools.extra_flags = gen_words();
    tools.link_libraries = gen_words();
    tools.compile_time_limit = *rc::gen::inRange(1, 100);
    const std::filesystem::path directory = "/" + *gen_word();

    std::vector<std::string> expected = {
        tools.compiler, "-std=" + tools.language_standard, "-O0"};
    expected.insert(expected.end(), tools.extra_flags.begin(),
                    tools.extra_flags.end());
    expected.push_back("-I" + directory.string());
    expected.push_back("-I" + tools.include_dir.string());
    expected.push_back("-o");
    expected.push_back((directory / "program").string());
    expected.push_back((directory / "main.cpp").string());
    expected.push_back(tools.library_file.string());
    expected.insert(expected.end(), tools.link_libraries.begin(),
                    tools.link_libraries.end());

    const auto command = compile_command(tools, directory);
    RC_ASSERT(shell_split(command, tools, directory, scratch) == expected);
  }));
}
