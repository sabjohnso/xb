// Behavior of xb_processor (xb_processor.hpp) on small schemas of the
// RELAX NG XML syntax.

#include "suite/file_io.hpp"
#include "xb_processor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <new>
#include <stdexcept>
#include <string>
#include <unistd.h>

namespace {

  namespace fs = std::filesystem;
  using namespace xb::relaxng_suite;
  using xb::suite::write_file;

  class scratch_directory {
  public:
    scratch_directory()
        : path_(fs::temp_directory_path() /
                ("xb_relaxng_processor_test_" + std::to_string(::getpid()))) {
      fs::create_directories(path_);
    }

    ~scratch_directory() {
      std::error_code ignored;
      fs::remove_all(path_, ignored);
    }

    fs::path
    write(const std::string& name, const std::string& text) const {
      write_file(path_ / name, text);
      return path_ / name;
    }

    const fs::path&
    path() const {
      return path_;
    }

  private:
    fs::path path_;
  };

  const std::string foo_schema =
      "<grammar xmlns=\"http://relaxng.org/ns/structure/1.0\"><start>"
      "<ref name=\"r\"/></start><define name=\"r\"><element name=\"foo\">"
      "<empty/></element></define></grammar>";

} // namespace

TEST_CASE("a correct schema loads and checks documents",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.write("s.rng", foo_schema));
  REQUIRE(out.outcome.result == verdict::valid);
  REQUIRE(out.schema != nullptr);
  CHECK(out.schema->check("<foo/>").result == verdict::valid);
  CHECK(out.schema->check("<bar/>").result == verdict::invalid);
}

TEST_CASE("a document that is not well formed is invalid",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.write("s.rng", foo_schema));
  REQUIRE(out.schema != nullptr);
  const auto checked = out.schema->check("<foo>");
  CHECK(checked.result == verdict::invalid);
  CHECK_FALSE(checked.detail.empty());
}

TEST_CASE("an incorrect schema is invalid and gives no schema",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.write("s.rng", "<thisIsJunk/>"));
  CHECK(out.outcome.result == verdict::invalid);
  CHECK_FALSE(out.outcome.detail.empty());
  CHECK(out.schema == nullptr);
}

TEST_CASE("a schema that is not well formed is invalid",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.write("s.rng", "<element"));
  CHECK(out.outcome.result == verdict::invalid);
}

TEST_CASE("externalRef uses only supplied resources", "[relaxng][processor]") {
  scratch_directory scratch;
  const std::string text =
      "<externalRef xmlns=\"http://relaxng.org/ns/structure/1.0\" "
      "href=\"other.rng\"/>";
  const auto missing = xb_processor().load(scratch.write("s.rng", text));
  CHECK(missing.outcome.result == verdict::not_checked);
  CHECK(missing.schema == nullptr);
  CHECK(missing.outcome.detail.find("missing resource other.rng") !=
        std::string::npos);
  auto loaded = xb_processor().load(scratch.path() / "s.rng",
                                    {{"other.rng", foo_schema}});
  REQUIRE(loaded.schema);
  CHECK(loaded.schema->check("<foo/>").result == verdict::valid);
  scratch.write("other.rng", foo_schema);
  const auto present = xb_processor().load(scratch.path() / "s.rng");
  CHECK(present.outcome.result == verdict::not_checked);
}

TEST_CASE("include never reads adjacent files", "[relaxng][processor]") {
  scratch_directory scratch;
  scratch.write("base.rng", foo_schema);
  const auto out = xb_processor().load(scratch.write(
      "s.rng",
      "<grammar xmlns=\"http://relaxng.org/ns/structure/1.0\"><include "
      "href=\"base.rng\"/></grammar>"));
  CHECK(out.outcome.result == verdict::not_checked);
  CHECK(out.schema == nullptr);
}

TEST_CASE("an element of another namespace called include is not a use of "
          "include",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.write(
      "s.rng",
      "<element name=\"foo\" xmlns=\"http://relaxng.org/ns/structure/1.0\" "
      "xmlns:x=\"urn:x\"><x:include/><empty/></element>"));
  CHECK(out.outcome.detail.find("externalRef and include") ==
        std::string::npos);
}

TEST_CASE("only an error in the schema is a refusal: an error that is not "
          "about the schema is not a verdict",
          "[relaxng][processor]") {
  // A schema error: not XML, not RELAX NG, or a reference without a
  // definition.
  CHECK(is_schema_error(std::runtime_error("XML parse error at line 1: x")));
  CHECK(is_schema_error(std::runtime_error("rng_parser: unknown element <x>")));
  CHECK(is_schema_error(std::runtime_error("rng_schema: undefined ref a")));
  CHECK_FALSE(is_schema_error(
      std::runtime_error("schema_set: unresolved type reference 'a'")));
  // An unsupported construct or an error of xb itself.
  CHECK_FALSE(is_schema_error(std::runtime_error("rng_translate: expected a")));
  CHECK_FALSE(
      is_schema_error(std::runtime_error("schema_set: duplicate type")));
  CHECK_FALSE(is_schema_error(std::invalid_argument("The element x is not")));
  CHECK_FALSE(is_schema_error(std::logic_error("XML parse error")));
  CHECK_FALSE(is_schema_error(std::bad_alloc()));
  CHECK_FALSE(is_schema_error(std::runtime_error("")));
}

TEST_CASE("a failure that is not an error of the schema is not checked, with "
          "the reason",
          "[relaxng][processor]") {
  const auto out = load_failure(std::invalid_argument("The element x"));
  CHECK(out.outcome.result == verdict::not_checked);
  CHECK(out.outcome.detail == "xb cannot load the schema: The element x");
  const auto refused = load_failure(std::runtime_error("rng_parser: x"));
  CHECK(refused.outcome.result == verdict::invalid);
  CHECK(refused.outcome.detail == "rng_parser: x");
  CHECK(refused.schema == nullptr);
}

TEST_CASE("the compact syntax processor loads a schema through the compact "
          "syntax and checks the same documents",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out =
      xb_compact_processor().load(scratch.write("s.rng", foo_schema));
  REQUIRE(out.outcome.result == verdict::valid);
  REQUIRE(out.schema != nullptr);
  CHECK(out.schema->check("<foo/>").result == verdict::valid);
  CHECK(out.schema->check("<bar/>").result == verdict::invalid);
}

TEST_CASE("the compact syntax of a schema is written and read again",
          "[relaxng][processor]") {
  const auto text = compact_syntax_of(foo_schema);
  CHECK(text.find("element foo") != std::string::npos);
  CHECK(text.find("<grammar") == std::string::npos);
}

TEST_CASE("the compact syntax processor has the verdicts of the XML one for a "
          "schema that is not correct, and for externalRef",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto junk =
      xb_compact_processor().load(scratch.write("j.rng", "<thisIsJunk/>"));
  CHECK(junk.outcome.result == verdict::invalid);
  const auto external = xb_compact_processor().load(scratch.write(
      "e.rng", "<externalRef xmlns=\"http://relaxng.org/ns/structure/1.0\" "
               "href=\"x\"/>"));
  CHECK(external.outcome.result == verdict::not_checked);
  const auto missing = xb_compact_processor().load(scratch.path() / "no.rng");
  CHECK(missing.outcome.result == verdict::not_checked);
}

TEST_CASE("a failure of the compact syntax round trip is a failure to load, "
          "with the step",
          "[relaxng][processor]") {
  const auto out = compact_round_trip_failure(std::runtime_error("bad token"));
  CHECK(out.outcome.result == verdict::invalid);
  CHECK(out.outcome.detail == "compact syntax round trip: bad token");
  CHECK(out.schema == nullptr);
}

TEST_CASE("a compact syntax text that the reader refuses is a failure of "
          "the round trip",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_compact_processor([](std::string) {
                     return std::string("element {");
                   }).load(scratch.write("s.rng", foo_schema));
  CHECK(out.outcome.result == verdict::invalid);
  CHECK(out.outcome.detail.rfind("compact syntax round trip: ", 0) == 0U);
  CHECK(out.outcome.detail.size() >
        std::string("compact syntax round trip: ").size());
  CHECK(out.schema == nullptr);
}

TEST_CASE("a failure between the writer and the reader is a failure of the "
          "round trip, with its message",
          "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_compact_processor([](std::string) -> std::string {
                     throw std::runtime_error("writer broke");
                   }).load(scratch.write("s.rng", foo_schema));
  CHECK(out.outcome.result == verdict::invalid);
  CHECK(out.outcome.detail == "compact syntax round trip: writer broke");
  CHECK(out.schema == nullptr);
}

TEST_CASE("a schema that is not RELAX NG is refused before the round trip",
          "[relaxng][processor]") {
  scratch_directory scratch;
  bool filter_called = false;
  const auto out = xb_compact_processor([&](std::string text) {
                     filter_called = true;
                     return text;
                   }).load(scratch.write("s.rng", "<thisIsJunk/>"));
  CHECK(out.outcome.result == verdict::invalid);
  CHECK(out.outcome.detail.rfind("compact syntax round trip: ", 0) != 0U);
  CHECK_FALSE(filter_called);
}

TEST_CASE("a file that cannot be read is not checked", "[relaxng][processor]") {
  scratch_directory scratch;
  const auto out = xb_processor().load(scratch.path() / "missing.rng");
  CHECK(out.outcome.result == verdict::not_checked);
  CHECK(out.schema == nullptr);
}
