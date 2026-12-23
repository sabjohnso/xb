#include "../compilation.hpp"

#include <xb/codegen.hpp>
#include <xb/cpp_writer.hpp>
#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_parser.hpp>
#include <xb/rng_pattern.hpp>
#include <xb/rng_simplify.hpp>
#include <xb/rng_translator.hpp>
#include <xb/schema_set.hpp>
#include <xb/type_map.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

using namespace xb;
using namespace xb::rng;

namespace fs = std::filesystem;

static const std::string docbook_ns = "http://docbook.org/ns/docbook";

static fs::path
schema_dir() {
  return fs::path(XB_STRINGIFY(XB_DOCBOOK_SCHEMA_DIR));
}

static std::string
read_file(const fs::path& path) {
  std::ifstream in(path);
  REQUIRE(in.good());
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static std::set<std::string>
define_names(const grammar_pattern& g) {
  std::set<std::string> names;
  for (const auto& d : g.defines)
    names.insert(d.name);
  return names;
}

static pattern
parse_rng() {
  auto xml = read_file(schema_dir() / "docbook.rng");
  expat_reader reader(xml);
  rng_xml_parser parser;
  return parser.parse(reader);
}

static pattern
parse_rnc() {
  auto src = read_file(schema_dir() / "docbook.rnc");
  rng_compact_parser parser;
  return parser.parse(src);
}

static pattern
simplify_rng() {
  return rng_simplify(parse_rng());
}

static schema_set
translate_rng() {
  auto simplified = simplify_rng();
  auto ss = rng_translate(simplified);
  ss.resolve();
  return ss;
}

static codegen_options
docbook_codegen_options() {
  codegen_options opts;
  opts.mode = output_mode::split;
  opts.namespace_map = {
      {docbook_ns, "docbook"},
  };
  return opts;
}

static std::vector<cpp_file>
generate_docbook() {
  auto ss = translate_rng();
  auto opts = docbook_codegen_options();
  auto types = type_map::defaults();
  codegen gen(ss, types, opts);
  return gen.generate();
}

// ===== Phase A: RNG parsing (XML syntax) =====

TEST_CASE("DocBook RNG schema parses without errors",
          "[docbook][integration][parse]") {
  REQUIRE(fs::exists(schema_dir() / "docbook.rng"));

  auto result = parse_rng();

  REQUIRE(result.holds<grammar_pattern>());

  auto& grammar = result.get<grammar_pattern>();
  REQUIRE(grammar.start != nullptr);
  CHECK(grammar.defines.size() >= 100);

  INFO("Parsed " << grammar.defines.size() << " defines from docbook.rng");
}

// ===== Phase A2: RNC parsing (compact syntax) =====

TEST_CASE("DocBook RNC schema parses without errors",
          "[docbook][integration][parse]") {
  REQUIRE(fs::exists(schema_dir() / "docbook.rnc"));

  auto result = parse_rnc();

  REQUIRE(result.holds<grammar_pattern>());

  auto& grammar = result.get<grammar_pattern>();
  REQUIRE(grammar.start != nullptr);
  CHECK(grammar.defines.size() >= 100);

  INFO("Parsed " << grammar.defines.size() << " defines from docbook.rnc");
}

// ===== Phase A3: Parser equivalence =====

TEST_CASE("RNG and RNC parsers produce the same define names",
          "[docbook][integration][parse]") {
  auto rng_result = parse_rng();
  auto rnc_result = parse_rnc();

  REQUIRE(rng_result.holds<grammar_pattern>());
  REQUIRE(rnc_result.holds<grammar_pattern>());

  auto rng_names = define_names(rng_result.get<grammar_pattern>());
  auto rnc_names = define_names(rnc_result.get<grammar_pattern>());

  // Filter out __start__ synthetic define (RNC parser implementation detail)
  rnc_names.erase("__start__");

  CHECK(rng_names == rnc_names);

  if (rng_names != rnc_names) {
    for (const auto& name : rng_names) {
      if (!rnc_names.count(name)) WARN("In RNG but not RNC: " << name);
    }
    for (const auto& name : rnc_names) {
      if (!rng_names.count(name)) WARN("In RNC but not RNG: " << name);
    }
  }
}

// ===== Phase B: Simplification =====

TEST_CASE("DocBook RNG schema simplifies without errors",
          "[docbook][integration][simplify]") {
  auto parsed = parse_rng();
  REQUIRE(parsed.holds<grammar_pattern>());

  auto simplified = rng_simplify(std::move(parsed));

  REQUIRE(simplified.holds<grammar_pattern>());

  auto& grammar = simplified.get<grammar_pattern>();
  REQUIRE(grammar.start != nullptr);
  CHECK(grammar.defines.size() >= 50);

  INFO("Simplified to " << grammar.defines.size() << " defines");
}

// ===== Phase C: Translation to schema_set =====

TEST_CASE("DocBook RNG translates to schema_set",
          "[docbook][integration][translate]") {
  auto ss = translate_rng();

  SECTION("Has DocBook target namespace") {
    bool found_ns = false;
    for (const auto& s : ss.schemas()) {
      if (s.target_namespace() == docbook_ns) {
        found_ns = true;
        break;
      }
    }
    CHECK(found_ns);
  }

  SECTION("Has element declarations") {
    // The translator generates elements from RNG defines. Due to
    // context-sensitive content models (OBSTACLES.org), many RNG defines
    // collapse when deduplicated by name. DocBook 5.0 currently produces
    // a small number of top-level elements through the RNG translator.
    int element_count = 0;
    for (const auto& s : ss.schemas())
      element_count += static_cast<int>(s.elements().size());
    CHECK(element_count > 0);
    INFO("Generated " << element_count << " element declarations");
  }

  SECTION("Complex types generated") {
    // Translation should produce complex types from element definitions
    int complex_count = 0;
    for (const auto& s : ss.schemas())
      complex_count += static_cast<int>(s.complex_types().size());
    CHECK(complex_count > 10);
    INFO("Generated " << complex_count << " complex types");
  }
}

// ===== Phase D: Code generation =====

TEST_CASE("DocBook generates C++ code", "[docbook][integration][codegen]") {
  auto files = generate_docbook();

  REQUIRE(!files.empty());

  bool has_header = false;
  for (const auto& f : files) {
    if (f.kind == file_kind::header) has_header = true;
  }
  CHECK(has_header);

  INFO("Generated " << files.size() << " files");
}

TEST_CASE("DocBook generated readers and writers round trip an article",
          "[docbook][integration][compile][roundtrip]") {
  auto schemas = translate_rng();
  auto types = type_map::defaults();
  for (auto mode : {output_mode::split, output_mode::header_only}) {
    CAPTURE(mode);
    auto opts = docbook_codegen_options();
    opts.mode = mode;
    const auto files = codegen(schemas, types, opts).generate();
    REQUIRE_FALSE(files.empty());
    integration::compilation build;
    cpp_writer writer;
    for (const auto& file : files) {
      std::ofstream(build.directory() / file.filename) << writer.write(file);
      if (file.kind == file_kind::source) build.add_source(file.filename);
    }
    std::ofstream(build.directory() / "main.cpp")
        << R"cpp(#include "docbook.hpp"
#include <xb/expat_reader.hpp>
#include <xb/ostream_writer.hpp>
#include <sstream>

int main() {
  const std::string xml = "<article xmlns='http://docbook.org/ns/docbook'><title>Example</title><para>Hello</para></article>";
  xb::expat_reader reader(xml);
  reader.read();
  auto value=docbook::read_article(reader);
  if(!value.title_ || value.para_.size()!=1 || std::get<0>(value.para_[0]->content.at(0))!="Hello") return 1;
  std::ostringstream os;
  {
    xb::ostream_writer writer(os);
    writer.start_element({"http://docbook.org/ns/docbook","article"});
    writer.namespace_declaration("","http://docbook.org/ns/docbook");
    docbook::write_article(value,writer);
    writer.end_element();
  }
  xb::expat_reader again(os.str());
  again.read();
  if(again.name()!=xb::qname{"http://docbook.org/ns/docbook","article"}) return 2;
  auto second=docbook::read_article(again);
  return second.title_ && std::get<0>(second.title_->content.at(0))=="Example" &&
    second.para_.size()==1 && std::get<0>(second.para_[0]->content.at(0))=="Hello" ? 0 : 3;
}
)cpp";
    REQUIRE(std::system(build.build_command().c_str()) == 0);
    CHECK(build.run() == 0);
  }
}
