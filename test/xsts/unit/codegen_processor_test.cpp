// Verdicts of the codegen processor (codegen_processor.hpp) on small fixture
// files.  Some tests use the real compiler; most use a fake compiler (a
// shell script that writes a shell script as the program), so that each
// branch of the processor runs in a short time.

#include "codegen_processor.hpp"

#include "codegen_toolchain.hpp"
#include "subprocess.hpp"
#include "suite/file_io.hpp"
#include "testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>

#include <stdlib.h>

#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#ifndef XB_XSTS_TEST_DATA_DIR
#error "XB_XSTS_TEST_DATA_DIR must name the directory of the fixture files"
#endif

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xsts;
  using xb::suite::testing::scratch_directory;

  fs::path
  data(const std::string& file) {
    return fs::path(XB_XSTS_TEST_DATA_DIR) / file;
  }

  load_outcome
  load_with(const toolchain& tools, const std::vector<std::string>& files) {
    std::vector<fs::path> paths;
    for (const auto& f : files)
      paths.push_back(data(f));
    return codegen_processor(tools).load(paths);
  }

  load_outcome
  load(const std::vector<std::string>& files) {
    return load_with(build_toolchain(), files);
  }

  // Sets TMPDIR to a new empty directory for the life of the object, so that
  // the temporary directories of another process do not change the count.
  class private_temporary_root {
  public:
    private_temporary_root() {
      const auto old = std::getenv("TMPDIR");
      if (old != nullptr) old_ = old;
      had_old_ = old != nullptr;
      auto pattern =
          (fs::temp_directory_path() / "xb_xsts_test_XXXXXX").string();
      if (mkdtemp(pattern.data()) != nullptr) {
        root_ = pattern;
        setenv("TMPDIR", pattern.c_str(), 1);
      }
    }

    private_temporary_root(const private_temporary_root&) = delete;
    private_temporary_root&
    operator=(const private_temporary_root&) = delete;

    ~private_temporary_root() {
      if (had_old_) {
        setenv("TMPDIR", old_.c_str(), 1);
      } else {
        unsetenv("TMPDIR");
      }
      std::error_code ignored;
      fs::remove_all(root_, ignored);
    }

  private:
    std::string old_;
    bool had_old_ = false;
    fs::path root_;
  };

  // The names of the temporary directories of the processor.
  std::set<std::string>
  temporary_directories() {
    std::set<std::string> names;
    for (const auto& entry :
         fs::directory_iterator(fs::temp_directory_path())) {
      const auto name = entry.path().filename().string();
      if (name.rfind(temporary_directory_prefix, 0) == 0) names.insert(name);
    }
    return names;
  }

  // A compiler that is a shell script.  It runs `before`, then writes the
  // shell script `program_body` to the file that follows "-o", and makes it
  // executable.  `program_body` has the instance as "$1".
  class fake_compiler {
  public:
    fake_compiler(const std::string& before, const std::string& program_body) {
      xb::suite::write_file(
          script(), "#!/bin/sh\ntouch '" + marker().string() + "'\n" + before +
                        "\nout=\n"
                        "while [ $# -gt 0 ]; do\n"
                        "  if [ \"$1\" = \"-o\" ]; then out=\"$2\"; fi\n"
                        "  shift\n"
                        "done\n"
                        "cat > \"$out\" <<'PROGRAM_END'\n"
                        "#!/bin/sh\n" +
                        program_body +
                        "\nPROGRAM_END\n"
                        "chmod +x \"$out\"\n");
      fs::permissions(script(), fs::perms::owner_all);
    }

    fs::path
    script() const {
      return scratch_.path() / "compiler.sh";
    }

    fs::path
    marker() const {
      return scratch_.path() / "compiler-ran";
    }

    // A toolchain that uses the script, with short limits.
    toolchain
    tools(int compile_limit = 20, int run_limit = 20) const {
      toolchain t;
      t.compiler = script().string();
      t.include_dir = "/unused";
      t.library_file = "/unused";
      t.compile_time_limit = compile_limit;
      t.run_time_limit = run_limit;
      return t;
    }

  private:
    scratch_directory scratch_;
  };

  // The check of the valid instance with a fake program body.
  check_outcome
  check_with_program(const std::string& program_body, int run_limit = 20,
                     const std::string& instance = "codegen-ok-valid.xml") {
    const fake_compiler compiler("", program_body);
    const auto loaded =
        load_with(compiler.tools(20, run_limit), {"codegen-ok.xsd"});
    INFO(loaded.outcome.detail);
    REQUIRE(loaded.schema != nullptr);
    return loaded.schema->check(data(instance));
  }

} // namespace

TEST_CASE("A schema whose generated code builds is valid, and it checks a "
          "valid instance",
          "[xsts][codegen_processor]") {
  const auto loaded = load({"codegen-ok.xsd"});
  INFO(loaded.outcome.detail);
  REQUIRE(loaded.outcome.result == verdict::valid);
  REQUIRE(loaded.schema != nullptr);

  const auto valid = loaded.schema->check(data("codegen-ok-valid.xml"));
  INFO(valid.detail);
  CHECK(valid.result == verdict::valid);
  CHECK(valid.detail.empty());
}

TEST_CASE("An instance that the validator rejects is invalid, with the "
          "line of the validator",
          "[xsts][codegen_processor]") {
  const auto loaded = load({"codegen-ok.xsd"});
  REQUIRE(loaded.schema != nullptr);
  const auto invalid = loaded.schema->check(data("codegen-ok-invalid.xml"));
  CHECK(invalid.result == verdict::invalid);
  CHECK(invalid.detail ==
        data("codegen-ok-invalid.xml").string() +
            ":2:54: /{urn:codegen}order/{urn:codegen}count[1]: Invalid value: "
            "The text is not an integer.");
}

TEST_CASE("An instance that is not well-formed is invalid, and the program "
          "does not run",
          "[xsts][codegen_processor]") {
  const fake_compiler compiler("", "touch \"$1.ran\"");
  const auto loaded = load_with(compiler.tools(), {"codegen-ok.xsd"});
  REQUIRE(loaded.schema != nullptr);
  const auto broken = loaded.schema->check(data("not-well-formed.xml"));
  CHECK(broken.result == verdict::invalid);
  CHECK(broken.detail.rfind("not well-formed: ", 0) == 0U);
  CHECK_FALSE(fs::exists(data("not-well-formed.xml").string() + ".ran"));
}

TEST_CASE("A schema that does not parse is invalid, with the reason",
          "[xsts][codegen_processor]") {
  const auto broken = load({"not-well-formed.xsd"});
  CHECK(broken.outcome.result == verdict::invalid);
  CHECK(broken.outcome.detail == "XML parse error at line 3: no element found");
  CHECK(broken.schema == nullptr);
}

TEST_CASE("A schema that is not valid is invalid, without a compiler run and "
          "without a temporary directory",
          "[xsts][codegen_processor]") {
  const fake_compiler compiler("", "true");
  const private_temporary_root root;
  const auto before = temporary_directories();
  const auto bad = load_with(compiler.tools(), {"unresolved.xsd"});
  CHECK(bad.outcome.result == verdict::invalid);
  CHECK_FALSE(bad.outcome.detail.empty());
  CHECK(bad.schema == nullptr);
  CHECK(temporary_directories() == before);
  // The compiler script touches its marker file when it starts.
  CHECK_FALSE(fs::exists(compiler.marker()));
  const auto good = load_with(compiler.tools(), {"codegen-ok.xsd"});
  CHECK(good.schema != nullptr);
  CHECK(fs::exists(compiler.marker()));
}

TEST_CASE("A file that cannot be read is not checked",
          "[xsts][codegen_processor]") {
  const auto missing = load({"no-such-file.xsd"});
  CHECK(missing.outcome.result == verdict::not_checked);
  CHECK(missing.outcome.detail ==
        "cannot read " + data("no-such-file.xsd").string());
  CHECK(missing.schema == nullptr);

  const fake_compiler compiler("", "true");
  const auto loaded = load_with(compiler.tools(), {"codegen-ok.xsd"});
  REQUIRE(loaded.schema != nullptr);
  const auto instance = loaded.schema->check(data("no-such-file.xml"));
  CHECK(instance.result == verdict::not_checked);
  CHECK(instance.detail == "cannot read " + data("no-such-file.xml").string());
}

TEST_CASE("A list binding compiles and round trips its items",
          "[xsts][codegen_processor]") {
  const auto list = load({"codegen-list.xsd"});
  INFO(list.outcome.detail);
  REQUIRE(list.schema);
  scratch_directory dir;
  const auto input = dir.path() / "numbers.xml";
  xb::suite::write_file(input, "<numbers> 01  -2  3 </numbers>");
  const auto result = list.schema->check(input);
  INFO(result.detail);
  CHECK(result.result == verdict::valid);
}

TEST_CASE("The processor reports the first valid but lossy edit",
          "[xsts][codegen_processor]") {
  const auto missing = check_with_program(R"(sed 's/ id="a1"//' "$1")");
  CHECK(missing.result == verdict::invalid);
  CHECK(missing.detail == "XML differs at /{urn:codegen}order[1]/@id");
  const auto changed = check_with_program(R"(sed 's/>pen</>pencil</' "$1")");
  CHECK(changed.result == verdict::invalid);
  CHECK(changed.detail ==
        "XML differs at /{urn:codegen}order[1]/{urn:codegen}item[1]/text()");
  const auto equivalent = check_with_program(R"(sed 's/>2</>002</' "$1")");
  CHECK(equivalent.result == verdict::valid);
}

TEST_CASE("The first line with an error of the compiler is the detail, and "
          "the directory is removed",
          "[xsts][codegen_processor]") {
  const fake_compiler compiler(
      "echo 'note: first'; echo 'main.cpp:3: error: broken'; echo 'more'; "
      "exit 1",
      "true");
  const private_temporary_root root;
  const auto before = temporary_directories();
  const auto failed = load_with(compiler.tools(), {"codegen-ok.xsd"});
  CHECK(failed.outcome.result == verdict::invalid);
  CHECK(failed.outcome.detail == "main.cpp:3: error: broken");
  CHECK(failed.schema == nullptr);
  CHECK(temporary_directories() == before);
}

TEST_CASE("The detail of a compiler error does not hold the name of the "
          "temporary directory, so the report is the same in each run",
          "[xsts][codegen_processor]") {
  // The first -I argument is the directory of the program.
  const fake_compiler compiler(
      "for a in \"$@\"; do case \"$a\" in -I/*) d=\"${a#-I}\"; break;; "
      "esac; done\n"
      "echo \"$d/main.cpp:3: error: broken in $d/main.cpp\"; exit 1",
      "true");
  const auto first = load_with(compiler.tools(), {"codegen-ok.xsd"});
  const auto second = load_with(compiler.tools(), {"codegen-ok.xsd"});
  CHECK(first.outcome.detail == "main.cpp:3: error: broken in main.cpp");
  CHECK(first.outcome.detail == second.outcome.detail);
}

TEST_CASE("A compiler without a message gives a detail", "[xsts][codegen_"
                                                         "processor]") {
  const fake_compiler compiler("exit 1", "true");
  const auto failed = load_with(compiler.tools(), {"codegen-ok.xsd"});
  CHECK(failed.outcome.result == verdict::invalid);
  CHECK(failed.outcome.detail == "the compiler failed without a message");
}

TEST_CASE("A compiler that does not stop in the time limit is invalid, and "
          "the directory is removed",
          "[xsts][codegen_processor]") {
  const fake_compiler compiler("sleep 30", "true");
  const private_temporary_root root;
  const auto before = temporary_directories();
  const auto slow = load_with(compiler.tools(1, 20), {"codegen-ok.xsd"});
  CHECK(slow.outcome.result == verdict::invalid);
  CHECK(slow.outcome.detail == "the compiler did not stop");
  CHECK(slow.schema == nullptr);
  CHECK(temporary_directories() == before);
}

TEST_CASE("A program that echoes the instance gives a valid round trip",
          "[xsts][codegen_processor]") {
  const auto outcome = check_with_program("cat \"$1\"");
  CHECK(outcome.result == verdict::valid);
  CHECK(outcome.detail.empty());
}

TEST_CASE("A written document that the validator rejects is invalid, with "
          "the line of the validator",
          "[xsts][codegen_processor]") {
  const auto outcome = check_with_program("echo '<order'");
  CHECK(outcome.result == verdict::invalid);
  CHECK(outcome.detail.rfind(
            "the validator rejects the written document: not well-formed: ",
            0) == 0U);
  const auto invalid_value = check_with_program(
      "echo '<order xmlns=\"urn:codegen\"><item>a</item><count>x</count>"
      "</order>'");
  CHECK(invalid_value.result == verdict::invalid);
  CHECK(invalid_value.detail.find("the validator rejects the written "
                                  "document: the written document:") == 0U);
}

TEST_CASE("A program that does not stop in the time limit is invalid",
          "[xsts][codegen_processor]") {
  const auto outcome = check_with_program("sleep 30", 1);
  CHECK(outcome.result == verdict::invalid);
  CHECK(outcome.detail == "the program did not stop");
}

TEST_CASE("A program that fails gives its message, or its status",
          "[xsts][codegen_processor]") {
  const auto with_message = check_with_program("echo 'step failed' >&2\n"
                                               "echo 'second' >&2\nexit 3");
  CHECK(with_message.result == verdict::invalid);
  CHECK(with_message.detail == "step failed");

  const auto silent = check_with_program("exit 7");
  CHECK(silent.result == verdict::invalid);
  CHECK(silent.detail == "the program failed with status 7");
}

TEST_CASE("A program that a signal ends is invalid",
          "[xsts][codegen_processor]") {
  const auto outcome = check_with_program("exec kill -KILL $$");
  CHECK(outcome.result == verdict::invalid);
  // The shell or timeout may print a message ("Killed"), and then the
  // detail is that line; otherwise it is the status of the shell.
  CHECK((outcome.detail == "Killed" ||
         outcome.detail == "the program failed with status 137"));
}

TEST_CASE("A round trip that does not give an equal value is invalid, with "
          "the failed step",
          "[xsts][codegen_processor]") {
  // The value NaN is not equal to itself.
  const auto loaded = load({"codegen-nan.xsd"});
  INFO(loaded.outcome.detail);
  REQUIRE(loaded.schema != nullptr);
  const auto nan = loaded.schema->check(data("codegen-nan.xml"));
  CHECK(nan.result == verdict::invalid);
  CHECK(nan.detail.find("not equal") != std::string::npos);
}

TEST_CASE("The loaded schema removes its temporary directory",
          "[xsts][codegen_processor]") {
  const fake_compiler compiler("", "true");
  const private_temporary_root root;
  const auto before = temporary_directories();
  {
    const auto loaded = load_with(compiler.tools(), {"codegen-ok.xsd"});
    REQUIRE(loaded.schema != nullptr);
    CHECK(temporary_directories().size() == before.size() + 1);
  }
  CHECK(temporary_directories() == before);
}

TEST_CASE("The run of the generated code runs only the tests that expect "
          "valid",
          "[xsts][codegen_processor]") {
  CHECK(codegen_configuration().only_expected_valid);
  CHECK(codegen_configuration().supported_tokens.count("1.1") == 1U);
}
