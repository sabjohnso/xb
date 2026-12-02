// Laws of the file I/O of the suite drivers (suite/file_io.hpp).

#include "suite/file_io.hpp"

#include "testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>

using namespace xb::suite;
using xb::suite::testing::scratch_directory;

TEST_CASE("A file reads back the bytes that were written", "[suite][file_io]") {
  const scratch_directory scratch;
  CHECK(rc::check([&](const std::string& text) {
    const auto file = scratch.path() / "f.txt";
    write_file(file, text);
    RC_ASSERT(read_file(file) == text);
  }));
}

TEST_CASE("write_file creates the missing directories", "[suite][file_io]") {
  const scratch_directory scratch;
  const auto file = scratch.path() / "a" / "b" / "f.txt";
  write_file(file, "x");
  CHECK(read_file(file) == "x");
}

TEST_CASE("An unreadable file throws with the path", "[suite][file_io]") {
  const scratch_directory scratch;
  const auto file = scratch.path() / "missing.txt";
  try {
    read_file(file);
    FAIL("no exception");
  } catch (const unreadable_file& e) {
    CHECK(std::string(e.what()) == "cannot read " + file.string());
    CHECK(std::string(e.what()) == unreadable_message(file));
  }
}

TEST_CASE("A file that cannot be written throws with the path",
          "[suite][file_io]") {
  const scratch_directory scratch;
  write_file(scratch.path() / "blocked", "a file, not a directory");
  const auto file = scratch.path() / "blocked" / "f.txt";
  try {
    write_file(file, "x");
    FAIL("no exception");
  } catch (const std::runtime_error& e) {
    CHECK(std::string(e.what()) == "cannot write " + file.string());
  }
}
