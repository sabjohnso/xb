// Laws of the subprocess helpers (subprocess.hpp).

#include "subprocess.hpp"

#include "suite/file_io.hpp"
#include "testing/environment_variable.hpp"
#include "testing/scratch_directory.hpp"
#include "word_generator.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

#include <filesystem>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using namespace xb::xsts;
using xb::suite::testing::environment_variable;
using xb::suite::testing::scratch_directory;
using xb::xsts::testing::gen_word;

namespace {

  namespace fs = std::filesystem;

  // While the object lives, the directory has no write permission.
  class unwritable_directory {
  public:
    explicit unwritable_directory(fs::path path) : path_(std::move(path)) {
      fs::permissions(path_, fs::perms::owner_read | fs::perms::owner_exec,
                      fs::perm_options::replace);
    }

    unwritable_directory(const unwritable_directory&) = delete;
    unwritable_directory&
    operator=(const unwritable_directory&) = delete;

    ~unwritable_directory() {
      std::error_code ignored;
      fs::permissions(path_, fs::perms::owner_all, fs::perm_options::replace,
                      ignored);
    }

  private:
    fs::path path_;
  };

  // While the object lives, the process cannot start another process (the
  // limit of processes of the user is 0), so fork fails.
  class no_new_processes {
  public:
    no_new_processes() {
      ::getrlimit(RLIMIT_NPROC, &old_);
      rlimit none = old_;
      none.rlim_cur = 0;
      active_ = ::setrlimit(RLIMIT_NPROC, &none) == 0;
    }

    no_new_processes(const no_new_processes&) = delete;
    no_new_processes&
    operator=(const no_new_processes&) = delete;

    ~no_new_processes() {
      if (active_) ::setrlimit(RLIMIT_NPROC, &old_);
    }

    bool
    active() const {
      return active_;
    }

  private:
    rlimit old_{};
    bool active_ = false;
  };

  // The words that a program gets, written one for each line by a script
  // that prints each argument followed by a NUL byte.
  std::vector<std::string>
  words_seen_by_program(const scratch_directory& scratch,
                        const std::vector<std::string>& words) {
    const auto script = scratch.path() / "args.sh";
    const auto out = scratch.path() / "args.out";
    xb::suite::write_file(
        script,
        "#!/bin/sh\nfor a in \"$@\"; do printf '%s\\0' \"$a\"; done > '" +
            out.string() + "'\n");
    fs::permissions(script, fs::perms::owner_all);
    std::vector<std::string> line = {script.string()};
    line.insert(line.end(), words.begin(), words.end());
    run_command(command_line(line));
    const auto text = xb::suite::read_file(out);
    std::vector<std::string> seen;
    std::string current;
    for (const char c : text) {
      if (c == '\0') {
        seen.push_back(current);
        current.clear();
      } else {
        current += c;
      }
    }
    return seen;
  }

} // namespace

TEST_CASE("A program sees the words of a command line exactly",
          "[xsts][subprocess]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    const auto words =
        *rc::gen::container<std::vector<std::string>>(gen_word());
    RC_ASSERT(words_seen_by_program(scratch, words) == words);
  }));
}

TEST_CASE("The quoting of a word is exact", "[xsts][subprocess]") {
  CHECK(shell_quote("") == "''");
  CHECK(shell_quote("a b") == "'a b'");
  CHECK(shell_quote("it's") == "'it'\\''s'");
  CHECK(command_line({}) == "");
  CHECK(command_line({"a", "b c"}) == "'a' 'b c'");
}

TEST_CASE("run_command gives the exit code, and 128 plus the signal",
          "[xsts][subprocess]") {
  CHECK(run_command("exit 0") == 0);
  CHECK(run_command("exit 5") == 5);
  CHECK(run_command("kill -SEGV $$") == 139);
  CHECK(run_command("kill -KILL $$") == 137);
}

TEST_CASE("run_command does not give 0 when the shell does not start",
          "[xsts][subprocess]") {
  if (::geteuid() == 0) SKIP("root can start a process when the limit is 0");
  {
    const no_new_processes none;
    REQUIRE(none.active());
    // -1 (POSIX), or 127 (glibc, which reports a failed spawn as the exit
    // code of a shell that did not find the program).
    const auto status = run_command("exit 0");
    CHECK((status == -1 || status == 127));
  }
  CHECK(run_command("exit 0") == 0);
}

TEST_CASE("run_captured writes the output and the error of the program to "
          "two files, and gives the code",
          "[xsts][subprocess]") {
  const scratch_directory scratch;
  const auto out = scratch.path() / "an out's file";
  const auto err = scratch.path() / "err";
  CHECK(run_captured(20,
                     {"/bin/sh", "-c",
                      "printf 'to out'; printf 'to err' >&2; "
                      "exit 3"},
                     out, err) == 3);
  CHECK(read_text_or_empty(out) == "to out");
  CHECK(read_text_or_empty(err) == "to err");
  CHECK(run_captured(1, {"sleep", "30"}, out, err) == exit_timeout);
  CHECK(run_captured(20, {"true"}, out, err) == 0);
  CHECK(read_text_or_empty(out).empty());
}

TEST_CASE("run_captured keeps each word of the program exactly",
          "[xsts][subprocess]") {
  const scratch_directory scratch;
  CHECK(rc::check([&] {
    const auto words =
        *rc::gen::container<std::vector<std::string>>(gen_word());
    std::vector<std::string> line = {
        "/bin/sh", "-c", "for a in \"$@\"; do printf '%s;' \"$a\"; done", "sh"};
    std::string expected;
    for (const auto& w : words) {
      line.push_back(w);
      expected += w + ";";
    }
    RC_ASSERT(run_captured(20, line, scratch.path() / "o",
                           scratch.path() / "e") == 0);
    RC_ASSERT(read_text_or_empty(scratch.path() / "o") == expected);
  }));
}

TEST_CASE("A command that does not stop in the time gives the code 124",
          "[xsts][subprocess]") {
  CHECK(run_command(limited_command(1, {"sleep", "30"})) == exit_timeout);
  CHECK(run_command(limited_command(30, {"true"})) == 0);
  CHECK(limited_command(7, {"a b", "c"}) == "timeout 7 'a b' 'c'");
}

TEST_CASE("A temporary directory is new, empty and removed with the object",
          "[xsts][subprocess]") {
  fs::path first_path;
  {
    const temporary_directory first;
    const temporary_directory second;
    first_path = first.path();
    CHECK(first.path() != second.path());
    CHECK(fs::is_directory(first.path()));
    CHECK(fs::is_empty(first.path()));
    CHECK(first.path().filename().string().rfind(temporary_directory_prefix,
                                                 0) == 0U);
    xb::suite::write_file(first.path() / "sub" / "f", "x");
  }
  CHECK_FALSE(fs::exists(first_path));
}

TEST_CASE("A temporary directory that the system cannot make is an error "
          "that names the directory of the system",
          "[xsts][subprocess]") {
  if (::geteuid() == 0) SKIP("root can write to each directory");
  const scratch_directory scratch;
  const unwritable_directory unwritable(scratch.path());
  const environment_variable tmpdir("TMPDIR", scratch.path().string());
  try {
    const temporary_directory directory;
    FAIL("no exception");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()) ==
          "cannot create a temporary directory in " + scratch.path().string());
  }
}

TEST_CASE("The text of a file that cannot be read is empty",
          "[xsts][subprocess]") {
  const scratch_directory scratch;
  CHECK(read_text_or_empty(scratch.path() / "none").empty());
  xb::suite::write_file(scratch.path() / "f", "text");
  CHECK(read_text_or_empty(scratch.path() / "f") == "text");
}
