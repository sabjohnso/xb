// GCC emits a false -Wmaybe-uninitialized when particle values (whose
// variant includes std::unique_ptr<model_group>) are emplaced/pushed
// into containers at -O3. The analyzer traces destruction through the
// inactive unique_ptr arm. Matched by the pop at EOF.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include <xb/codegen.hpp>
#include <xb/cpp_writer.hpp>
#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>
#include <xb/type_map.hpp>
#include <xb/validation/grammar.hpp>
#include <xb/validation/validation_error.hpp>
#include <xb/validation/validator.hpp>

#include <catch2/catch_test_macros.hpp>

#define STRINGIFY_HELPER(x) #x
#define STRINGIFY(x) STRINGIFY_HELPER(x)

#include <sys/wait.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

using namespace xb;

namespace fs = std::filesystem;

// Write generated files to a temp directory and compile them
static bool
compile_generated_files(const std::vector<cpp_file>& files,
                        const std::string& test_name) {
  auto tmp_dir = fs::temp_directory_path() / ("xb_test_" + test_name);
  fs::create_directories(tmp_dir);

  cpp_writer writer;

  for (const auto& file : files) {
    auto path = tmp_dir / file.filename;
    std::ofstream out(path);
    out << writer.write(file);
  }

  // Write a main.cpp that includes only header files
  auto main_path = tmp_dir / "main.cpp";
  {
    std::ofstream out(main_path);
    for (const auto& file : files) {
      if (file.kind == file_kind::header)
        out << "#include \"" << file.filename << "\"\n";
    }
    out << "int main() { return 0; }\n";
  }

  // Collect source files for compilation
  std::string source_files;
  for (const auto& file : files) {
    if (file.kind == file_kind::source) {
      source_files += ' ';
      source_files += (tmp_dir / file.filename).string();
    }
  }

  // Compile with the system C++ compiler
  std::string include_dir = STRINGIFY(XB_INCLUDE_DIR);
  std::string lib_file = STRINGIFY(XB_LIB_FILE);

  // When the library was built with sanitizers (RelWithDebInfo), pass
  // the same flags to the subprocess so it can link the sanitizer runtime.
  std::string sanitizer_flags;
  if (XB_SANITIZERS)
    sanitizer_flags = "-fsanitize=undefined -fsanitize=address ";

  std::string cmd;
  if (source_files.empty()) {
    // Header-only: syntax check suffices
    cmd = "c++ -std=c++20 -fsyntax-only -I" + tmp_dir.string() + " -I" +
          include_dir + " " + main_path.string() + " 2>&1";
  } else {
    // Split mode: compile and link all translation units against xb runtime
    auto exe_path = tmp_dir / "test_exe";
    cmd = "c++ -std=c++20 " + sanitizer_flags + "-I" + tmp_dir.string() +
          " -I" + include_dir + " -o " + exe_path.string() + " " +
          main_path.string() + source_files + " " + lib_file + " -lexpat 2>&1";
  }
  int rc = std::system(cmd.c_str());

  // Cleanup
  fs::remove_all(tmp_dir);

  return rc == 0;
}

TEST_CASE("generate from sequence + attributes compiles",
          "[codegen][compile]") {
  schema s;
  s.set_target_namespace("http://example.com/order");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  // Simple enum type
  facet_set side_facets;
  side_facets.enumeration = {"Buy", "Sell"};
  s.add_simple_type(simple_type(qname{"http://example.com/order", "SideType"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, side_facets));

  // Complex type with sequence + attributes
  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/order", "symbol"}, qname{xs, "string"}));
  particles.emplace_back(element_decl(
      qname{"http://example.com/order", "quantity"}, qname{xs, "int"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/order", "price"},
                   qname{xs, "double"}),
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "id"}, qname{xs, "string"}, true, {}, {}});
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/order", "SideType"},
                   true,
                   {},
                   {}});

  s.add_complex_type(
      complex_type(qname{"http://example.com/order", "OrderType"}, false, false,
                   std::move(ct), std::move(attrs)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "sequence_attrs"));
}

TEST_CASE("generate from choice compiles", "[codegen][compile]") {
  schema s;
  s.set_target_namespace("http://example.com/msg");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/msg", "text"},
                                      qname{xs, "string"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/msg", "code"}, qname{xs, "int"}));
  model_group choice(compositor_kind::choice, std::move(particles));

  content_type ct(content_kind::element_only,
                  complex_content(qname{}, derivation_method::restriction,
                                  std::move(choice)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/msg", "MessageType"}, false, false,
                   std::move(ct)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "choice"));
}

TEST_CASE("generate from enumeration compiles", "[codegen][compile]") {
  schema s;
  s.set_target_namespace("http://example.com/types");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  facet_set facets;
  facets.enumeration = {"Red", "Green", "Blue", "Alpha-Channel"};
  s.add_simple_type(simple_type(qname{"http://example.com/types", "ColorType"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, facets));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "enumeration"));
}

TEST_CASE("generate from two schemas with cross-reference compiles",
          "[codegen][compile]") {
  std::string xs = "http://www.w3.org/2001/XMLSchema";

  schema s1;
  s1.set_target_namespace("http://example.com/base");
  s1.add_simple_type(simple_type(qname{"http://example.com/base", "IDType"},
                                 simple_type_variety::atomic,
                                 qname{xs, "string"}));

  schema s2;
  s2.set_target_namespace("http://example.com/app");
  s2.add_import(schema_import{"http://example.com/base", ""});

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/app", "id"},
                   qname{"http://example.com/base", "IDType"}));
  particles.emplace_back(element_decl(qname{"http://example.com/app", "name"},
                                      qname{xs, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s2.add_complex_type(
      complex_type(qname{"http://example.com/app", "EntityType"}, false, false,
                   std::move(ct)));

  schema_set ss;
  ss.add(std::move(s1));
  ss.add(std::move(s2));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 2);
  CHECK(compile_generated_files(files, "cross_ref"));
}

TEST_CASE("generate from xb-typemap.xsd compiles", "[codegen][compile]") {
  // Parse the actual xb-typemap.xsd
  std::string schema_path =
      std::string(STRINGIFY(XB_SCHEMA_DIR)) + "/xb-typemap.xsd";
  std::ifstream file(schema_path);
  REQUIRE(file.good());
  std::string xml((std::istreambuf_iterator<char>(file)),
                  std::istreambuf_iterator<char>());

  expat_reader reader(xml);
  schema_parser parser;
  auto s = parser.parse(reader);

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(!files.empty());
  // The generated code should at least compile syntactically
  CHECK(compile_generated_files(files, "typemap_xsd"));
}

// ===== Split mode compile tests =====

TEST_CASE("split mode: sequence + attributes compiles",
          "[codegen][compile][split]") {
  schema s;
  s.set_target_namespace("http://example.com/order");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  facet_set side_facets;
  side_facets.enumeration = {"Buy", "Sell"};
  s.add_simple_type(simple_type(qname{"http://example.com/order", "SideType"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, side_facets));

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/order", "symbol"}, qname{xs, "string"}));
  particles.emplace_back(element_decl(
      qname{"http://example.com/order", "quantity"}, qname{xs, "int"}));
  particles.emplace_back(
      element_decl(qname{"http://example.com/order", "price"},
                   qname{xs, "double"}),
      occurrence{0, 1});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  std::vector<attribute_use> attrs;
  attrs.push_back({qname{"", "id"}, qname{xs, "string"}, true, {}, {}});
  attrs.push_back({qname{"", "side"},
                   qname{"http://example.com/order", "SideType"},
                   true,
                   {},
                   {}});

  s.add_complex_type(
      complex_type(qname{"http://example.com/order", "OrderType"}, false, false,
                   std::move(ct), std::move(attrs)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  REQUIRE(files.size() == 2);
  CHECK(compile_generated_files(files, "split_sequence_attrs"));
}

TEST_CASE("compile: complex type with open content",
          "[codegen][compile][open_content]") {
  std::string xs = "http://www.w3.org/2001/XMLSchema";

  schema s;
  s.set_target_namespace("http://example.com/oc");

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/oc", "data"},
                                      qname{xs, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  open_content oc{
      open_content_mode::interleave,
      wildcard{wildcard_ns_constraint::any, {}, process_contents::lax, {}, {}}};

  s.add_complex_type(complex_type(qname{"http://example.com/oc", "FlexType"},
                                  false, false, std::move(ct), {}, {}, {},
                                  std::move(oc)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "open_content"));
}

TEST_CASE("generate from CTA element compiles", "[codegen][compile][cta]") {
  schema s;
  s.set_target_namespace("http://example.com/cta");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  // Alternative types (each with a "kind" attribute for CTA dispatch)
  std::vector<attribute_use> car_attrs;
  car_attrs.push_back({qname{"", "kind"}, qname{xs, "string"}, true, {}, {}});
  std::vector<particle> car_particles;
  car_particles.emplace_back(
      element_decl(qname{"http://example.com/cta", "doors"}, qname{xs, "int"}));
  model_group car_seq(compositor_kind::sequence, std::move(car_particles));
  content_type car_ct(content_kind::element_only,
                      complex_content(qname{}, derivation_method::restriction,
                                      std::move(car_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/cta", "CarType"},
                                  false, false, std::move(car_ct),
                                  std::move(car_attrs)));

  std::vector<attribute_use> truck_attrs;
  truck_attrs.push_back({qname{"", "kind"}, qname{xs, "string"}, true, {}, {}});
  std::vector<particle> truck_particles;
  truck_particles.emplace_back(element_decl(
      qname{"http://example.com/cta", "payload"}, qname{xs, "double"}));
  model_group truck_seq(compositor_kind::sequence, std::move(truck_particles));
  content_type truck_ct(content_kind::element_only,
                        complex_content(qname{}, derivation_method::restriction,
                                        std::move(truck_seq)));
  s.add_complex_type(complex_type(qname{"http://example.com/cta", "TruckType"},
                                  false, false, std::move(truck_ct),
                                  std::move(truck_attrs)));

  // Container type with CTA element
  std::vector<type_alternative> alts = {
      {std::string("@kind = 'car'"),
       qname{"http://example.com/cta", "CarType"}},
      {std::string("@kind = 'truck'"),
       qname{"http://example.com/cta", "TruckType"}},
  };

  std::vector<particle> particles;
  particles.emplace_back(
      element_decl(qname{"http://example.com/cta", "vehicle"},
                   qname{"http://example.com/cta", "CarType"}, false, false,
                   std::nullopt, std::nullopt, std::nullopt, std::move(alts)));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(qname{"http://example.com/cta", "GarageType"},
                                  false, false, std::move(ct)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "cta_element"));
}

// -- The test of a type alternative: the generated reader and the validator
// agree ------------------------------------------------------------------

namespace {

  // Compiles the header-only `files` with a main function that holds
  // `main_body` in the directory `tmp_dir`.  Gives true when the compiler
  // succeeds.  The program is `tmp_dir / "test_exe"`.
  bool
  build_program(const std::vector<cpp_file>& files,
                const std::string& main_body, const fs::path& tmp_dir,
                const std::string& extra_link_flags = "",
                const std::string& grammar_header = "") {
    fs::create_directories(tmp_dir);
    if (!grammar_header.empty()) {
      std::ofstream(tmp_dir / "xb_grammar.hpp") << grammar_header;
    }
    cpp_writer writer;
    for (const auto& file : files) {
      std::ofstream out(tmp_dir / file.filename);
      out << writer.write(file);
    }
    {
      std::ofstream out(tmp_dir / "main.cpp");
      if (!grammar_header.empty())
        out << "#include \"xb_grammar.hpp\"\n#include "
               "<xb/validation/validator.hpp>\n";
      for (const auto& file : files) {
        if (file.kind == file_kind::header)
          out << "#include \"" << file.filename << "\"\n";
      }
      out << "#include <xb/expat_reader.hpp>\n"
          << "#include <xb/ostream_writer.hpp>\n"
          << "#include <iostream>\n"
          << "#include <sstream>\n"
          << "int main() {\n"
          << main_body << "\n}\n";
    }
    std::string sanitizer_flags;
    if (XB_SANITIZERS)
      sanitizer_flags = "-fsanitize=undefined -fsanitize=address ";
    const auto exe = (tmp_dir / "test_exe").string();
    const std::string compile =
        "c++ -std=c++20 " + sanitizer_flags + "-I" + tmp_dir.string() + " -I" +
        STRINGIFY(XB_INCLUDE_DIR) + " -o " + exe + " " +
        (tmp_dir / "main.cpp").string() + " " + STRINGIFY(XB_LIB_FILE) +
        " -lexpat " + extra_link_flags + " 2>&1";
    return std::system(compile.c_str()) == 0;
  }

  // Compiles the header-only `files` with a main function that holds
  // `main_body`, runs the program, and gives its exit status (or -1 when
  // the compiler fails).
  int
  compile_and_run(const std::vector<cpp_file>& files,
                  const std::string& main_body, const std::string& test_name,
                  const std::string& extra_link_flags = "") {
    auto tmp_dir = fs::temp_directory_path() / ("xb_run_" + test_name);
    int status = -1;
    if (build_program(files, main_body, tmp_dir, extra_link_flags)) {
      const int raw = std::system((tmp_dir / "test_exe").string().c_str());
      status = WIFEXITED(raw) ? WEXITSTATUS(raw) : -1;
    }
    fs::remove_all(tmp_dir);
    return status;
  }

  // The type Other needs a child x.  The type Base has no child.  So the
  // validator accepts an element vehicle without a child only when it chose
  // Base.
  const char* const cta_agree_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:c"
           targetNamespace="urn:c" elementFormDefault="qualified">
  <xs:complexType name="Base"><xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="Other">
    <xs:sequence><xs:element name="x" type="xs:string"/></xs:sequence>
    <xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="Garage"><xs:sequence>
    <xs:element name="vehicle" type="Base">
      <xs:alternative test="@kind != 'car'" type="Other"/>
      <xs:alternative type="Base"/>
    </xs:element>
  </xs:sequence></xs:complexType>
  <xs:element name="garage" type="Garage"/>
</xs:schema>)";

  schema_set
  parse_text_schema(const std::string& xsd) {
    expat_reader reader(xsd);
    schema_parser parser;
    schema_set set;
    set.add(parser.parse(reader));
    set.resolve();
    return set;
  }

} // namespace

TEST_CASE("CTA != is false for an absent attribute: the generated reader and "
          "the validator choose the same type",
          "[codegen][compile][cta][validation]") {
  auto ss = parse_text_schema(cta_agree_schema);
  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  // The documents, and the type that the test selects.  base is the index 1
  // of the variant in the generated type, and other is the index 0.
  struct example {
    std::string document;
    bool expect_base;
  };

  const std::vector<example> examples = {
      {"<garage xmlns=\"urn:c\"><vehicle/></garage>", true},
      {"<garage xmlns=\"urn:c\"><vehicle kind=\"car\"/></garage>", true},
      {"<garage xmlns=\"urn:c\"><vehicle kind=\"bus\"><x>1</x></vehicle>"
       "</garage>",
       false},
      {"<garage xmlns=\"urn:c\"><vehicle kind=\"\"><x>1</x></vehicle>"
       "</garage>",
       false},
  };
  const auto compiled = validation::grammar::compile(ss);
  for (const auto& e : examples) {
    INFO(e.document);
    expat_reader reader(e.document);
    validation::collect_errors errors;
    validation::validate(reader, compiled, errors);
    CHECK(errors.errors().empty());

    const std::string body =
        "xb::expat_reader reader(R\"xml(" + e.document +
        ")xml\");\n reader.read();\n auto g = c::read_garage(reader);\n"
        " return static_cast<int>(g.vehicle.index());";
    CHECK(compile_and_run(files, body, "cta_agree") == (e.expect_base ? 1 : 0));
  }
}

// The values of a test hold a quote mark, a backslash, a line feed, a carriage
// return and a tab.  Each of them is written in a C++ string literal of the
// generated reader, and each must stay the same character.  (A character
// reference in an attribute value is not normalized, so the schema and the
// documents can hold these characters.)
namespace {

  const char* const cta_escape_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:c"
           targetNamespace="urn:c" elementFormDefault="qualified">
  <xs:complexType name="Base"><xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="Other">
    <xs:sequence><xs:element name="x" type="xs:string"/></xs:sequence>
    <xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="Garage"><xs:sequence>
    <xs:element name="vehicle" type="Other">
      <xs:alternative test="@kind = 'q&quot;q'" type="Base"/>
      <xs:alternative test="@kind = 'b\b'" type="Base"/>
      <xs:alternative test="@kind = 'n&#10;n'" type="Base"/>
      <xs:alternative test="@kind = 'r&#13;r'" type="Base"/>
      <xs:alternative test="@kind = 't&#9;t'" type="Base"/>
      <xs:alternative type="Other"/>
    </xs:element>
  </xs:sequence></xs:complexType>
  <xs:element name="garage" type="Garage"/>
</xs:schema>)";

} // namespace

TEST_CASE(
    "CTA values with a quote, a backslash, a line feed, a carriage return "
    "and a tab: the generated reader and the validator choose the same "
    "type",
    "[codegen][compile][cta][validation]") {
  auto ss = parse_text_schema(cta_escape_schema);
  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();
  REQUIRE(files.size() == 1);

  // The type Base has no child, and the type Other needs the child x.  The
  // index of the variant is 0 for Base and 1 for Other.
  struct example {
    std::string document;
    int expected_index;
  };

  const std::string open = "<garage xmlns=\"urn:c\"><vehicle kind=\"";
  const std::string empty_close = "\"/></garage>";
  const std::string full_close = "\"><x>1</x></vehicle></garage>";
  const std::vector<example> examples = {
      {open + "q&quot;q" + empty_close, 0}, {open + "b\\b" + empty_close, 0},
      {open + "n&#10;n" + empty_close, 0},  {open + "r&#13;r" + empty_close, 0},
      {open + "t&#9;t" + empty_close, 0},   {open + "q'q" + full_close, 1},
      {open + "b/b" + full_close, 1},       {open + "n n" + full_close, 1},
      {open + "r r" + full_close, 1},       {open + "t t" + full_close, 1},
  };

  const auto compiled = validation::grammar::compile(ss);
  std::string body = "const char* const documents[] = {\n";
  std::string indexes;
  for (const auto& e : examples) {
    INFO(e.document);
    expat_reader reader(e.document);
    validation::collect_errors errors;
    validation::validate(reader, compiled, errors);
    CHECK(errors.errors().empty());
    body += "R\"xml(" + e.document + ")xml\",\n";
    indexes += std::to_string(e.expected_index) + ",";
  }
  body += "};\nconst int expected[] = {" + indexes + "};\n" +
          "for (int i = 0; i < " + std::to_string(examples.size()) +
          "; ++i) {\n"
          "  xb::expat_reader reader(documents[i]);\n  reader.read();\n"
          "  auto g = c::read_garage(reader);\n"
          "  if (static_cast<int>(g.vehicle.index()) != expected[i]) "
          "return i + 1;\n}\nreturn 0;";
  CHECK(compile_and_run(files, body, "cta_escape") == 0);
}

// The pattern of a restriction has the XSD meaning in the generated check and
// in the validator: the dot does not match a line feed or a carriage return,
// \d is a digit, and $ is an ordinary character (the std::regex engine would
// read it as an anchor).
namespace {

  // A text of a pattern test: in the code of the generated check (a C++
  // literal) and in the document (the characters that need a reference).
  struct pattern_example {
    std::string cpp_text;
    std::string xml_text;
  };

  // The results of one pattern for a list of texts, as bit masks: bit i is
  // set when the text number i is valid.  `validator` is the mask of the
  // validator, and `generated` is the mask of the generated check (or -1
  // when the code does not compile).
  struct pattern_masks {
    int validator = 0;
    int generated = -1;
  };

  pattern_masks
  run_pattern(const std::string& pattern,
              const std::vector<pattern_example>& examples,
              const std::string& test_name,
              validation_engine engine = validation_engine::std_regex) {
    const std::string schema_text =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:p"
           targetNamespace="urn:p" elementFormDefault="qualified">
  <xs:simpleType name="Shaped"><xs:restriction base="xs:string">
    <xs:pattern value=")" +
        pattern + R"("/>
  </xs:restriction></xs:simpleType>
  <xs:element name="shaped" type="Shaped"/>
</xs:schema>)";
    auto ss = parse_text_schema(schema_text);
    auto types = type_map::defaults();
    codegen_options options;
    options.pattern_engine = engine;
    codegen gen(ss, types, options);
    auto files = gen.generate();
    const auto compiled = validation::grammar::compile(ss);
    pattern_masks masks;
    std::string body = "const char* const texts[] = {";
    for (std::size_t i = 0; i < examples.size(); ++i) {
      const std::string document =
          "<shaped xmlns=\"urn:p\">" + examples[i].xml_text + "</shaped>";
      expat_reader reader(document);
      validation::collect_errors errors;
      validation::validate(reader, compiled, errors);
      if (errors.errors().empty()) masks.validator |= 1 << i;
      body += "\"" + examples[i].cpp_text + "\",";
    }
    body += "};\nint mask = 0;\nfor (int i = 0; i < " +
            std::to_string(examples.size()) +
            "; ++i) {\n  if (p::validate_shaped(texts[i])) mask |= 1 << i;\n}\n"
            "return mask;";
    const std::string extra_link_flags =
        engine == validation_engine::re2 ? "-lre2 -pthread" : "";
    masks.generated = compile_and_run(files, body, test_name, extra_link_flags);
    return masks;
  }

} // namespace

TEST_CASE("pattern facet: the generated check and the validator agree on the "
          "dot, \\d and $",
          "[codegen][compile][pattern][validation]") {
  const std::vector<pattern_example> examples = {
      {"x5$", "x5$"},   {"x5", "x5"},         {"5$", "5$"},
      {"xx5$", "xx5$"}, {"\\n5$", "&#10;5$"}, {"\\r5$", "&#13;5$"},
      {"$5$", "$5$"},   {"x5$$", "x5$$"},
  };
  const auto masks = run_pattern(R"(.\d$)", examples, "pattern_agree");
  // The cases must not all agree trivially: x5$ is valid, and x5 is not.
  CHECK((masks.validator & 1) != 0);
  CHECK((masks.validator & 2) == 0);
  CHECK(masks.generated == masks.validator);
}

// \i and \c are the XML name start characters and the XML name characters.
// The std::regex dialect has the ASCII ones, and the texts here are ASCII.
TEST_CASE("pattern facet: the generated check and the validator agree on \\i "
          "and \\c",
          "[codegen][compile][pattern][validation]") {
  const std::vector<pattern_example> examples = {
      {"abc", "abc"}, {"a-b.c1", "a-b.c1"}, {"_x", "_x"}, {":x", ":x"},
      {"1a", "1a"},   {"a b", "a b"},       {"-a", "-a"}, {"", ""},
  };
  const auto masks = run_pattern(R"(\i\c*)", examples, "pattern_name_agree");
  // The cases must not all agree trivially.
  CHECK((masks.validator & 1) != 0);
  CHECK((masks.validator & 16) == 0);
  CHECK(masks.generated == masks.validator);
}

// The same two laws with the RE2 engine.  The generated code links to RE2,
// so these tests exist only when the build has a system RE2 (the link flag
// is -lre2).  The structural test in codegen_test.cpp stays for the other
// builds.
#ifdef XB_TEST_RE2_RUN
TEST_CASE("generated grammar header works without the source schema",
          "[codegen][compile][validation]") {
  const auto g =
      validation::grammar::compile(parse_text_schema(cta_agree_schema));
  const auto dir = fs::temp_directory_path() / "xb_run_grammar_header";
  const std::string body = R"cpp(
    const auto& g = xb_generated::document_grammar();
    for (std::string kind : {"car", "bike"}) {
      std::string xml = "<garage xmlns='urn:c'><vehicle kind='" + kind + "'/></garage>";
      xb::expat_reader reader(xml);
      xb::validation::collect_errors errors;
      xb::validation::validate(reader, g, errors);
      if (errors.errors().empty() != (kind == "car")) return 1;
    }
    return 0;
  )cpp";
  REQUIRE(build_program({}, body, dir, "-lre2 -pthread", g.cpp_header()));
  CHECK(std::system((dir / "test_exe").string().c_str()) == 0);
  fs::remove_all(dir);
}

TEST_CASE("RE2 Unicode blocks agree at adjacent block boundaries",
          "[codegen][compile][pattern][validation][re2]") {
  const std::vector<pattern_example> examples = {
      {"ÿ", "ÿ"}, {"Ā", "Ā"}, {"ſ", "ſ"}, {"ƀ", "ƀ"}};
  const auto positive = run_pattern(R"(\p{IsLatinExtended-A})", examples,
                                    "block", validation_engine::re2);
  CHECK(positive.validator == 6);
  CHECK(positive.generated == positive.validator);
  const auto inverse = run_pattern(R"([\P{IsLatinExtended-A}])", examples,
                                   "inverse_block", validation_engine::re2);
  CHECK(inverse.validator == 9);
  CHECK(inverse.generated == inverse.validator);
}

TEST_CASE("RE2 pattern facet: the generated check and the validator agree on "
          "the dot, \\d and $",
          "[codegen][compile][pattern][validation][re2]") {
  const std::vector<pattern_example> examples = {
      {"x5$", "x5$"},   {"x5", "x5"},         {"5$", "5$"},
      {"xx5$", "xx5$"}, {"\\n5$", "&#10;5$"}, {"\\r5$", "&#13;5$"},
      {"$5$", "$5$"},   {"x5$$", "x5$$"},
  };
  const auto masks = run_pattern(R"(.\d$)", examples, "re2_pattern_agree",
                                 validation_engine::re2);
  CHECK((masks.validator & 1) != 0);
  CHECK((masks.validator & 2) == 0);
  CHECK(masks.generated == masks.validator);
}

TEST_CASE("RE2 pattern facet: the generated check and the validator agree on "
          "\\i and \\c",
          "[codegen][compile][pattern][validation][re2]") {
  const std::vector<pattern_example> examples = {
      {"abc", "abc"}, {"a-b.c1", "a-b.c1"}, {"_x", "_x"}, {":x", ":x"},
      {"1a", "1a"},   {"a b", "a b"},       {"-a", "-a"}, {"", ""},
  };
  const auto masks = run_pattern(R"(\i\c*)", examples, "re2_pattern_name_agree",
                                 validation_engine::re2);
  CHECK((masks.validator & 1) != 0);
  CHECK((masks.validator & 16) == 0);
  // The XML name start characters include the colon (the fixed reference).
  CHECK((masks.validator & 8) != 0);
  CHECK(masks.generated == masks.validator);
}
#endif

TEST_CASE("split mode: xb-typemap.xsd compiles", "[codegen][compile][split]") {
  std::string schema_path =
      std::string(STRINGIFY(XB_SCHEMA_DIR)) + "/xb-typemap.xsd";
  std::ifstream file(schema_path);
  REQUIRE(file.good());
  std::string xml((std::istreambuf_iterator<char>(file)),
                  std::istreambuf_iterator<char>());

  expat_reader reader(xml);
  schema_parser parser;
  auto s = parser.parse(reader);

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen_options opts;
  opts.mode = output_mode::split;
  codegen gen(ss, types, opts);
  auto files = gen.generate();

  REQUIRE(files.size() == 2);
  CHECK(compile_generated_files(files, "split_typemap_xsd"));
}

// ===== XSD 1.1: Assertion compile tests =====

TEST_CASE("generate from complex type with assertion compiles",
          "[codegen][compile][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/assert");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> particles;
  particles.emplace_back(element_decl(
      qname{"http://example.com/assert", "start"}, qname{xs, "int"}));
  particles.emplace_back(element_decl(qname{"http://example.com/assert", "end"},
                                      qname{xs, "int"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(complex_type(
      qname{"http://example.com/assert", "DateRange"}, false, false,
      std::move(ct), {}, {}, std::nullopt, std::nullopt, {{"end >= start"}}));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "assertion_compile"));
}

TEST_CASE("generate unsupported assertion compiles",
          "[codegen][compile][assertion]") {
  schema s;
  s.set_target_namespace("http://example.com/assert");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/assert", "x"},
                                      qname{xs, "string"}));
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/assert", "FancyType"}, false,
                   false, std::move(ct), {}, {}, std::nullopt, std::nullopt,
                   {{"fn:string-length($value) > 5"}}));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "assertion_unsupported_compile"));
}

// ===== Facet & cardinality compile tests =====

TEST_CASE("generate from simple type with range facets compiles",
          "[codegen][compile][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/facet");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  facet_set facets;
  facets.min_inclusive = "0";
  facets.max_exclusive = "100";

  s.add_simple_type(simple_type(qname{"http://example.com/facet", "Percent"},
                                simple_type_variety::atomic, qname{xs, "int"},
                                facets));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "facet_range_compile"));
}

TEST_CASE("generate from simple type with pattern facet compiles",
          "[codegen][compile][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/facet");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  facet_set facets;
  facets.patterns = {"[A-Z]{3}"};

  s.add_simple_type(simple_type(qname{"http://example.com/facet", "CurrCode"},
                                simple_type_variety::atomic,
                                qname{xs, "string"}, facets));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "facet_pattern_compile"));
}

// Review finding 4: a schema with the XSD 1.1 date and duration types
// resolves, and the code that xb generates for it compiles.
TEST_CASE("generate from the XSD 1.1 date and duration types compiles",
          "[codegen][compile][xsd11]") {
  expat_reader reader(R"(
    <xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"
               targetNamespace="http://example.com/xsd11"
               xmlns="http://example.com/xsd11"
               elementFormDefault="qualified">
      <xs:element name="event">
        <xs:complexType>
          <xs:sequence>
            <xs:element name="stamp" type="xs:dateTimeStamp"/>
            <xs:element name="pause" type="xs:dayTimeDuration"/>
            <xs:element name="term" type="xs:yearMonthDuration"/>
          </xs:sequence>
        </xs:complexType>
      </xs:element>
    </xs:schema>)");
  schema_parser parser;
  schema_set ss;
  ss.add(parser.parse(reader));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "xsd11_date_duration_compile"));
}

TEST_CASE("generate from complex type with cardinality constraints compiles",
          "[codegen][compile][cardinality]") {
  schema s;
  s.set_target_namespace("http://example.com/card");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  std::vector<particle> particles;
  particles.emplace_back(element_decl(qname{"http://example.com/card", "item"},
                                      qname{xs, "string"}),
                         occurrence{1, 10});
  model_group seq(compositor_kind::sequence, std::move(particles));

  content_type ct(
      content_kind::element_only,
      complex_content(qname{}, derivation_method::restriction, std::move(seq)));

  s.add_complex_type(
      complex_type(qname{"http://example.com/card", "BoundedList"}, false,
                   false, std::move(ct)));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "cardinality_compile"));
}

// The schema parser keeps the occurrence of a top compositor as a sequence
// with the compositor as its only particle.  The generated code of that
// shape must compile.
namespace {

  // Generate the type T whose content is one compositor of two elements
  // (and a wildcard on request), with the occurrence 0 to unbounded when
  // `repeat` is true, and compile the code.
  bool
  top_compositor_compiles(const std::string& name, compositor_kind kind,
                          content_kind content, bool with_wildcard,
                          bool repeat) {
    schema s;
    s.set_target_namespace("http://example.com/repeat");
    const std::string xs = "http://www.w3.org/2001/XMLSchema";

    std::vector<particle> particles;
    particles.emplace_back(element_decl(qname{"http://example.com/repeat", "a"},
                                        qname{xs, "string"}));
    particles.emplace_back(element_decl(qname{"http://example.com/repeat", "b"},
                                        qname{xs, "int"}));
    if (with_wildcard) { particles.emplace_back(wildcard{}, occurrence{}); }
    model_group group(kind, std::move(particles));

    std::optional<model_group> top;
    if (repeat) {
      model_group wrapper(compositor_kind::sequence);
      wrapper.add_particle(
          particle(std::make_unique<model_group>(std::move(group)),
                   occurrence{0, unbounded}));
      top = std::move(wrapper);
    } else {
      top = std::move(group);
    }
    content_type ct(content,
                    complex_content(qname{}, derivation_method::restriction,
                                    std::move(top)));
    s.add_complex_type(complex_type(qname{"http://example.com/repeat", "T"},
                                    false, content == content_kind::mixed,
                                    std::move(ct)));

    schema_set ss;
    ss.add(std::move(s));
    ss.resolve();

    auto types = type_map::defaults();
    codegen gen(ss, types);
    auto files = gen.generate();
    return files.size() == 1 && compile_generated_files(files, name);
  }

} // namespace

TEST_CASE("generate from a plain top compositor compiles",
          "[codegen][compile][occurrence]") {
  CHECK(top_compositor_compiles("plain_sequence", compositor_kind::sequence,
                                content_kind::element_only, false, false));
  CHECK(top_compositor_compiles("plain_all_wildcard", compositor_kind::all,
                                content_kind::element_only, true, false));
  CHECK(top_compositor_compiles("plain_choice", compositor_kind::choice,
                                content_kind::element_only, false, false));
}

TEST_CASE("generate from a repeated top compositor compiles",
          "[codegen][compile][occurrence]") {
  CHECK(top_compositor_compiles("repeat_choice", compositor_kind::choice,
                                content_kind::element_only, false, true));
}

TEST_CASE("generate from a repeated top sequence or all compiles",
          "[codegen][compile][occurrence]") {
  CHECK(top_compositor_compiles("repeat_sequence", compositor_kind::sequence,
                                content_kind::element_only, false, true));
  CHECK(top_compositor_compiles("repeat_all_wildcard", compositor_kind::all,
                                content_kind::element_only, true, true));
}

namespace {

  const std::string repeat_schema_head =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">)";

  // (a, b?)* at the top of the type T.
  const std::string repeat_top_sequence_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence minOccurs="0" maxOccurs="unbounded">
    <xs:element name="a" type="xs:string"/>
    <xs:element name="b" type="xs:int" minOccurs="0"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // head, (a, b?)+, tail? in the type T: the repeated sequence is nested.
  const std::string repeat_nested_sequence_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="head" type="xs:string"/>
    <xs:sequence maxOccurs="unbounded">
      <xs:element name="a" type="xs:string"/>
      <xs:element name="b" type="xs:int" minOccurs="0"/>
    </xs:sequence>
    <xs:element name="tail" type="xs:int" minOccurs="0"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // The group G is (a, b?).  The type T repeats a reference to G.
  const std::string repeat_group_reference_schema = repeat_schema_head + R"(
  <xs:group name="G"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
    <xs:element name="b" type="xs:int" minOccurs="0"/>
  </xs:sequence></xs:group>
  <xs:complexType name="T"><xs:sequence>
    <xs:group ref="G" minOccurs="0" maxOccurs="unbounded"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // (a+, b)* of complex elements in the type T.
  const std::string repeat_inner_repeat_schema = repeat_schema_head + R"(
  <xs:complexType name="Leaf"><xs:sequence>
    <xs:element name="v" type="xs:int"/>
  </xs:sequence></xs:complexType>
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:element name="a" type="Leaf" maxOccurs="unbounded"/>
    <xs:element name="b" type="xs:string"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // (a, b?) of xs:all, repeated, in the type T.
  const std::string repeat_all_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:all minOccurs="0" maxOccurs="unbounded">
    <xs:element name="a" type="xs:string"/>
    <xs:element name="b" type="xs:int" minOccurs="0"/>
  </xs:all></xs:complexType></xs:schema>)";

  std::vector<cpp_file>
  generate_from_text(const std::string& xsd,
                     const codegen_options& options = codegen_options{}) {
    auto ss = parse_text_schema(xsd);
    auto types = type_map::defaults();
    codegen gen(ss, types, options);
    return gen.generate();
  }

  // The program reads `document` (the element t), writes the value again
  // as the element t, reads the written text, and runs `checks` on the first
  // value (named v).  `checks` returns a number other than 0 for a failure.
  // The program also checks that the writer output holds `written` and that
  // the second reading gives the same value.
  std::string
  round_trip_program(const std::string& document, const std::string& checks,
                     const std::string& written) {
    return "xb::expat_reader reader(R\"xml(" + document +
           ")xml\");\n reader.read();\n auto v = r::read_t(reader);\n" +
           checks +
           "\n std::ostringstream os;\n {\n"
           "  xb::ostream_writer writer(os);\n"
           "  writer.start_element(xb::qname{\"urn:r\", \"t\"});\n"
           "  writer.namespace_declaration(\"\", \"urn:r\");\n"
           "  r::write_t(v, writer);\n  writer.end_element();\n }\n"
           " if (os.str().find(R\"xml(" +
           written +
           ")xml\") == std::string::npos) return 90;\n"
           " xb::expat_reader again(os.str());\n again.read();\n"
           " if (!(r::read_t(again) == v)) return 91;\n return 0;";
  }

} // namespace

TEST_CASE("generate from a nested repeated sequence compiles",
          "[codegen][compile][occurrence]") {
  auto files = generate_from_text(repeat_nested_sequence_schema);
  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "repeat_nested_sequence"));
}

TEST_CASE("generate from a repeated group reference compiles",
          "[codegen][compile][occurrence]") {
  auto files = generate_from_text(repeat_group_reference_schema);
  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "repeat_group_reference"));
}

TEST_CASE("generate from a repeated sequence in the wrapped and split modes "
          "compiles",
          "[codegen][compile][occurrence]") {
  codegen_options wrapped;
  wrapped.encapsulation = encapsulation_mode::wrapped;
  auto wrapped_files =
      generate_from_text(repeat_nested_sequence_schema, wrapped);
  CHECK(compile_generated_files(wrapped_files, "repeat_wrapped"));

  codegen_options split;
  split.mode = output_mode::split;
  auto split_files = generate_from_text(repeat_top_sequence_schema, split);
  CHECK(compile_generated_files(split_files, "repeat_split"));
}

TEST_CASE("a repeated top sequence: the reader starts a new repetition and "
          "the writer gives the same elements",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_top_sequence_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a != \"1\" || v.group[0].b.has_value()) return 2;\n"
      " if (v.group[1].a != \"2\" || !v.group[1].b.has_value() ||"
      " *v.group[1].b != 2) return 3;";
  CHECK(compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\"><a>1</a><a>2</a><b>2</b></t>",
                            checks, "<a>1</a><a>2</a><b>2</b>"),
                        "repeat_top_sequence_run") == 0);
}

TEST_CASE("a nested repeated sequence: the elements before and after the "
          "group stay single fields",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_nested_sequence_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.head != \"h\" || !v.tail.has_value() || *v.tail != 4) return 1;\n"
      " if (v.group.size() != 2) return 2;\n"
      " if (v.group[0].a != \"1\" || !v.group[0].b.has_value() ||"
      " *v.group[0].b != 2) return 3;\n"
      " if (v.group[1].a != \"3\" || v.group[1].b.has_value()) return 4;";
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\"><head>h</head><a>1</a>"
                               "<b>2</b><a>3</a><tail>4</tail></t>",
                               checks,
                               "<head>h</head><a>1</a><b>2</b><a>3</a>"
                               "<tail>4</tail>"),
            "repeat_nested_sequence_run") == 0);
}

TEST_CASE("a repeated group reference: the reader and the writer use the "
          "elements of the group",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_group_reference_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a != \"x\" || v.group[0].b.has_value()) return 2;\n"
      " if (v.group[1].a != \"y\" || !v.group[1].b.has_value() ||"
      " *v.group[1].b != 7) return 3;";
  CHECK(compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\"><a>x</a><a>y</a><b>7</b></t>",
                            checks, "<a>x</a><a>y</a><b>7</b>"),
                        "repeat_group_reference_run") == 0);
}

TEST_CASE("a repeated element in a repeated sequence stays in its repetition "
          "until an earlier element comes",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_inner_repeat_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a.size() != 2 || v.group[0].a[1].v != 2 ||"
      " v.group[0].b != \"p\") return 2;\n"
      " if (v.group[1].a.size() != 1 || v.group[1].a[0].v != 3 ||"
      " v.group[1].b != \"q\") return 3;";
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><a><v>1</v></a><a><v>2</v></a><b>p</b>"
                "<a><v>3</v></a><b>q</b></t>",
                checks,
                "<a><v>1</v></a><a><v>2</v></a><b>p</b><a><v>3</v></a>"
                "<b>q</b>"),
            "repeat_inner_repeat_run") == 0);
}

TEST_CASE("a repeated xs:all: an element that is read twice starts a new "
          "repetition, and the writer writes the elements in the order of the "
          "schema",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_all_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a != \"1\" || !v.group[0].b.has_value() ||"
      " *v.group[0].b != 2) return 2;\n"
      " if (v.group[1].a != \"3\" || v.group[1].b.has_value()) return 3;";
  CHECK(compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\"><b>2</b><a>1</a><a>3</a></t>",
                            checks, "<a>1</a><b>2</b><a>3</a>"),
                        "repeat_all_run") == 0);
}

namespace {

  // (choice(x, y), z?)* in the type T.
  const std::string repeat_choice_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:choice>
      <xs:element name="x" type="xs:string"/>
      <xs:element name="y" type="xs:int"/>
    </xs:choice>
    <xs:element name="z" type="xs:int" minOccurs="0"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // (G, annotation*)* where G is a choice group: the shape of the type
  // schema in XMLSchema.xsd.
  const std::string repeat_choice_group_schema = repeat_schema_head + R"(
  <xs:group name="G"><xs:choice>
    <xs:element name="c" type="xs:string"/>
    <xs:element name="d" type="xs:int"/>
  </xs:choice></xs:group>
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:group ref="G"/>
    <xs:element name="annotation" type="xs:string" minOccurs="0"
                maxOccurs="unbounded"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // (choice(x, y))*: the shape of X509DataType in xmldsig.
  const std::string repeat_only_choice_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:choice>
      <xs:element name="x" type="xs:string"/>
      <xs:element name="y" type="xs:int"/>
    </xs:choice>
  </xs:sequence></xs:complexType></xs:schema>)";

} // namespace

TEST_CASE("a choice in a repeated sequence: a choice that is read again "
          "starts a new repetition, and the writer gives the same elements",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_choice_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 3) return 1;\n"
      " if (v.group[0].choice.index() != 0 ||"
      " std::get<0>(v.group[0].choice) != \"a\" ||"
      " !v.group[0].z.has_value() || *v.group[0].z != 1) return 2;\n"
      " if (v.group[1].choice.index() != 1 ||"
      " std::get<1>(v.group[1].choice) != 5 || v.group[1].z.has_value())"
      " return 3;\n"
      " if (v.group[2].choice.index() != 0 ||"
      " std::get<0>(v.group[2].choice) != \"b\") return 4;";
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\"><x>a</x><z>1</z><y>5</y>"
                               "<x>b</x></t>",
                               checks, "<x>a</x><z>1</z><y>5</y><x>b</x>"),
            "repeat_choice_run") == 0);
}

TEST_CASE("a choice group and a repeated element in a repeated sequence",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_choice_group_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 3) return 1;\n"
      " if (std::get<0>(v.group[0].choice) != \"1\" ||"
      " v.group[0].annotation.size() != 2 ||"
      " v.group[0].annotation[1] != \"q\") return 2;\n"
      " if (v.group[1].choice.index() != 1 ||"
      " v.group[1].annotation.size() != 0) return 3;\n"
      " if (std::get<0>(v.group[2].choice) != \"3\") return 4;";
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><c>1</c><annotation>p</annotation>"
                "<annotation>q</annotation><d>2</d><c>3</c></t>",
                checks,
                "<c>1</c><annotation>p</annotation><annotation>q</annotation>"
                "<d>2</d><c>3</c>"),
            "repeat_choice_group_run") == 0);
}

TEST_CASE("a repeated sequence with only a choice: each element is a "
          "repetition",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_only_choice_schema);
  REQUIRE(files.size() == 1);
  const std::string checks = " if (v.group.size() != 3) return 1;\n"
                             " if (std::get<0>(v.group[1].choice) != \"b\" ||"
                             " std::get<1>(v.group[2].choice) != 1) return 2;";
  CHECK(compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\"><x>a</x><x>b</x><y>1</y></t>",
                            checks, "<x>a</x><x>b</x><y>1</y>"),
                        "repeat_only_choice_run") == 0);
}

namespace {

  // (a, any)* in the type T.  The wildcard has the occurrence 1 to 1, and
  // its field is a vector: the wildcards in a row are in one repetition.
  const std::string repeat_wildcard_schema = repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:element name="a" type="xs:string"/>
    <xs:any processContents="lax"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // (a, c*) of xs:all, repeated, in the type T.
  const std::string repeat_all_repeating_member_schema =
      repeat_schema_head + R"(
  <xs:complexType name="T"><xs:all minOccurs="0" maxOccurs="unbounded">
    <xs:element name="a" type="xs:string"/>
    <xs:element name="c" type="xs:string" minOccurs="0"
                maxOccurs="unbounded"/>
  </xs:all></xs:complexType></xs:schema>)";

  // (a, choice(x, y)?)* and (a, choice(x, y)*)* in the type T.
  std::string
  repeat_choice_cardinality_schema(const std::string& choice_occurrence) {
    return repeat_schema_head + R"(
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:element name="a" type="xs:string"/>
    <xs:choice )" +
           choice_occurrence + R"(>
      <xs:element name="x" type="xs:string"/>
      <xs:element name="y" type="xs:int"/>
    </xs:choice>
  </xs:sequence></xs:complexType></xs:schema>)";
  }

  // A choice with every kind of alternative that the reader of a choice
  // handles: an element, a repeated element (the alternative is a vector), a
  // reference to an element, a reference to an abstract element with a
  // substitution group, and a reference to a choice group.  The choice is a
  // member of a repeated sequence.
  const std::string repeat_choice_alternatives_schema = repeat_schema_head + R"(
  <xs:complexType name="C"><xs:sequence>
    <xs:element name="r" type="xs:int"/>
  </xs:sequence></xs:complexType>
  <xs:element name="e1" type="xs:int"/>
  <xs:complexType name="D"><xs:sequence>
    <xs:element name="s" type="xs:int"/>
  </xs:sequence></xs:complexType>
  <xs:element name="e2" type="D"/>
  <xs:element name="shape" type="C" abstract="true"/>
  <xs:element name="circle" type="C" substitutionGroup="shape"/>
  <xs:group name="H"><xs:choice>
    <xs:element name="h1" type="xs:boolean"/>
    <xs:element ref="e2"/>
  </xs:choice></xs:group>
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:choice>
      <xs:element name="x" type="xs:string"/>
      <xs:element name="y" type="xs:double" maxOccurs="unbounded"/>
      <xs:element ref="e1"/>
      <xs:element ref="shape"/>
      <xs:group ref="H"/>
    </xs:choice>
    <xs:element name="z" type="xs:int" minOccurs="0"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  // The content of a repeated group that stays flattened: the abstract
  // element with a substitution group, and the element with a conditional
  // type.  The elements repeat, so the flattened code compiles.
  const std::string flattened_substitution_schema = repeat_schema_head + R"(
  <xs:complexType name="C"><xs:sequence>
    <xs:element name="r" type="xs:int"/>
  </xs:sequence></xs:complexType>
  <xs:element name="shape" type="C" abstract="true"/>
  <xs:element name="circle" type="C" substitutionGroup="shape"/>
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:element ref="shape" maxOccurs="unbounded"/>
  </xs:sequence></xs:complexType></xs:schema>)";

  const std::string flattened_conditional_type_schema = repeat_schema_head + R"(
  <xs:complexType name="A"><xs:sequence>
    <xs:element name="x" type="xs:string"/>
  </xs:sequence><xs:attribute name="k" type="xs:string"/></xs:complexType>
  <xs:complexType name="B"><xs:attribute name="k" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
    <xs:element name="item" type="B" maxOccurs="unbounded">
      <xs:alternative test="@k = '1'" type="A"/>
      <xs:alternative type="B"/>
    </xs:element>
  </xs:sequence></xs:complexType></xs:schema>)";

} // namespace

TEST_CASE("a wildcard in a repeated sequence repeats: wildcards in a row are "
          "in one repetition",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_wildcard_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a != \"1\" || v.group[0].any.size() != 2) return 2;\n"
      " if (v.group[1].a != \"2\" || v.group[1].any.size() != 1) return 3;";
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\"><a>1</a><q/><r/><a>2</a>"
                               "<s/></t>",
                               checks, "<a>1</a>"),
            "repeat_wildcard_run") == 0);
}

TEST_CASE("a repeated xs:all with a repeating member: the member stays in its "
          "repetition",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_all_repeating_member_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group.size() != 2) return 1;\n"
      " if (v.group[0].a != \"1\" || v.group[0].c.size() != 2 ||"
      " v.group[0].c[1] != \"y\") return 2;\n"
      " if (v.group[1].a != \"2\" || v.group[1].c.size() != 0) return 3;";
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><a>1</a><c>x</c><c>y</c><a>2</a></t>",
                checks, "<a>1</a><c>x</c><c>y</c><a>2</a>"),
            "repeat_all_repeating_run") == 0);
}

TEST_CASE("an optional choice and a repeated choice in a repeated sequence: "
          "the writer writes the std::optional and the std::vector",
          "[codegen][compile][occurrence][run]") {
  {
    auto files =
        generate_from_text(repeat_choice_cardinality_schema("minOccurs=\"0\""));
    REQUIRE(files.size() == 1);
    const std::string checks =
        " if (v.group.size() != 2) return 1;\n"
        " if (!v.group[0].choice.has_value() ||"
        " std::get<0>(*v.group[0].choice) != \"q\") return 2;\n"
        " if (v.group[1].choice.has_value()) return 3;";
    CHECK(
        compile_and_run(files,
                        round_trip_program("<t xmlns=\"urn:r\"><a>1</a><x>q</x>"
                                           "<a>2</a></t>",
                                           checks, "<a>1</a><x>q</x><a>2</a>"),
                        "repeat_optional_choice_run") == 0);
  }
  {
    auto files = generate_from_text(
        repeat_choice_cardinality_schema("minOccurs=\"0\" "
                                         "maxOccurs=\"unbounded\""));
    REQUIRE(files.size() == 1);
    const std::string checks = " if (v.group.size() != 2) return 1;\n"
                               " if (v.group[0].choice.size() != 3 ||"
                               " v.group[0].choice[1].index() != 1) return 2;\n"
                               " if (v.group[1].choice.size() != 0) return 3;";
    CHECK(compile_and_run(
              files,
              round_trip_program("<t xmlns=\"urn:r\"><a>1</a><x>p</x><y>2</y>"
                                 "<x>r</x><a>3</a></t>",
                                 checks,
                                 "<a>1</a><x>p</x><y>2</y><x>r</x><a>3</a>"),
              "repeat_repeated_choice_run") == 0);
  }
}

TEST_CASE("a choice in a repeated sequence: every kind of alternative is read "
          "into the repetition",
          "[codegen][compile][occurrence][run]") {
  auto files = generate_from_text(repeat_choice_alternatives_schema);
  REQUIRE(files.size() == 1);

  // The element, the repeated element, the reference to an element and the
  // reference to an abstract element: read and written back.  The index of
  // the alternative in the variant is 0 to 3.
  const std::string checks =
      " if (v.group.size() != 4) return 1;\n"
      " if (v.group[0].choice.index() != 0 ||"
      " v.group[1].choice.index() != 1 ||"
      " std::get<1>(v.group[1].choice).size() != 1 ||"
      " v.group[2].choice.index() != 2 ||"
      " std::get<2>(v.group[2].choice) != 7 ||"
      " v.group[3].choice.index() != 3 ||"
      " std::get<3>(v.group[3].choice).r != 3 ||"
      " !v.group[3].z.has_value() || *v.group[3].z != 9) return 2;";
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><x>a</x><y>1.5</y><e1>7</e1>"
                "<circle><r>3</r></circle><z>9</z></t>",
                checks,
                "<x>a</x><y>1.5</y><e1>7</e1><circle><r>3</r></circle>"
                "<z>9</z>"),
            "repeat_choice_alternatives_run") == 0);

  // The elements of a choice group in the choice: they are read into the
  // repetition (the writer of a choice does not write a group in a choice).
  CHECK(compile_and_run(
            files,
            "xb::expat_reader reader(R\"xml(<t xmlns=\"urn:r\"><h1>true</h1>"
            "<e2><s>8</s></e2></t>)xml\");\n reader.read();\n"
            " auto v = r::read_t(reader);\n"
            " if (v.group.size() != 2) return 1;\n"
            " if (v.group[0].choice.index() != 4 ||"
            " std::get<4>(v.group[0].choice) != true) return 2;\n"
            " if (v.group[1].choice.index() != 5 ||"
            " std::get<5>(v.group[1].choice).s != 8) return 3;\n"
            " return 0;",
            "repeat_choice_group_alternatives_run") == 0);
}

TEST_CASE("a repeated sequence in the wrapped mode: the reader and the writer "
          "use the repetitions",
          "[codegen][compile][occurrence][run]") {
  codegen_options wrapped;
  wrapped.encapsulation = encapsulation_mode::wrapped;
  auto files = generate_from_text(repeat_top_sequence_schema, wrapped);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.group_size() != 2) return 1;\n"
      " if (v.group(0).a != \"1\" || v.group(0).b.has_value()) return 2;\n"
      " if (v.group(1).a != \"2\" || !v.group(1).b.has_value() ||"
      " *v.group(1).b != 2) return 3;";
  CHECK(compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\"><a>1</a><a>2</a><b>2</b></t>",
                            checks, "<a>1</a><a>2</a><b>2</b>"),
                        "repeat_wrapped_run") == 0);
}

TEST_CASE("a repeated group with a substitution group or a conditional type "
          "stays flattened, and the flattened code compiles",
          "[codegen][compile][occurrence]") {
  auto substitution = generate_from_text(flattened_substitution_schema);
  REQUIRE(substitution.size() == 1);
  CHECK(compile_generated_files(substitution, "flattened_substitution"));

  auto conditional = generate_from_text(flattened_conditional_type_schema);
  REQUIRE(conditional.size() == 1);
  CHECK(compile_generated_files(conditional, "flattened_conditional_type"));
}

// -- The property of the reader and the writer of a repeated group ----------
//
// The law is: document -> items -> document -> items.  The program reads a
// valid document into the items, writes the items as a document, and reads
// that document into the items again.  The second items are the same as the
// first items, and the written document is the document that the test
// generator built (for xs:all, with the members of each repetition in the
// order of the schema).  The law does not say that "write, then read" is the
// identity on items: for an ambiguous shape, different items give the same
// document.  So the test starts with documents, and the generator only
// builds documents whose repetitions the reader finds again.

namespace {

  using random_engine = std::mt19937;

  std::size_t
  random_in(random_engine& rng, std::size_t low, std::size_t high) {
    return std::uniform_int_distribution<std::size_t>(low, high)(rng);
  }

  bool
  coin(random_engine& rng) {
    return random_in(rng, 0, 1) == 1;
  }

  std::string
  random_word(random_engine& rng) {
    std::string word;
    for (std::size_t i = random_in(rng, 1, 6); i > 0; --i)
      word += static_cast<char>('a' + random_in(rng, 0, 25));
    return word;
  }

  // The text of an element: the text in the document, and the text that the
  // writer gives for the same value.  For a word or a number they are the
  // same.  For a string they differ: the document spells a character with a
  // reference that the writer does not give.
  struct text_value {
    std::string document;
    std::string written;
  };

  text_value
  plain_text(const std::string& text) {
    return {text, text};
  }

  text_value
  random_number(random_engine& rng) {
    switch (random_in(rng, 0, 5)) {
      case 0:
        return plain_text(std::to_string(std::numeric_limits<int>::min()));
      case 1:
        return plain_text(std::to_string(std::numeric_limits<int>::max()));
      default:
        return plain_text(
            std::to_string(static_cast<int>(random_in(rng, 0, 2000)) - 1000));
    }
  }

  // An xs:string value: a word, the empty string, or a text with the
  // characters that need escaping.  `raw` is the value.
  text_value
  string_text(const std::string& raw) {
    text_value text;
    for (const char c : raw) {
      switch (c) {
        case '&':
          text.document += "&#38;";
          text.written += "&amp;";
          break;
        case '<':
          text.document += "&lt;";
          text.written += "&lt;";
          break;
        case '>':
          text.document += ">";
          text.written += "&gt;";
          break;
        case '"':
          text.document += "&quot;";
          text.written += "\"";
          break;
        default:
          text.document += c;
          text.written += c;
          break;
      }
    }
    return text;
  }

  text_value
  random_string(random_engine& rng) {
    static const std::vector<std::string> special = {
        "",    "&",     "<",     ">",      "\"",
        "a&b", "x<y>z", "&amp;", "<<&&>>", "say \"hi\""};
    return string_text(random_in(rng, 0, 2) == 0
                           ? special[random_in(rng, 0, special.size() - 1)]
                           : random_word(rng));
  }

  std::string
  element_text(const std::string& name, const std::string& text) {
    return "<" + name + ">" + text + "</" + name + ">";
  }

  // The body of a document, and the body that the writer must give.
  struct generated_document {
    std::string document;
    std::string expected;

    void
    add(const std::string& name, const text_value& text) {
      document += element_text(name, text.document);
      expected += element_text(name, text.written);
    }
  };

  generated_document
  top_sequence_document(random_engine& rng) {
    generated_document result;
    for (std::size_t i = random_in(rng, 0, 4); i > 0; --i) {
      result.add("a", random_string(rng));
      if (coin(rng)) result.add("b", random_number(rng));
    }
    return result;
  }

  generated_document
  nested_sequence_document(random_engine& rng) {
    generated_document result;
    result.add("head", random_string(rng));
    for (std::size_t i = random_in(rng, 1, 4); i > 0; --i) {
      result.add("a", random_string(rng));
      if (coin(rng)) result.add("b", random_number(rng));
    }
    if (coin(rng)) result.add("tail", random_number(rng));
    return result;
  }

  generated_document
  inner_repeat_document(random_engine& rng) {
    generated_document result;
    for (std::size_t i = random_in(rng, 1, 3); i > 0; --i) {
      for (std::size_t j = random_in(rng, 1, 3); j > 0; --j) {
        const auto leaf = element_text("v", random_number(rng).document);
        result.add("a", plain_text(leaf));
      }
      result.add("b", random_string(rng));
    }
    return result;
  }

  generated_document
  choice_document(random_engine& rng) {
    generated_document result;
    for (std::size_t i = random_in(rng, 1, 4); i > 0; --i) {
      if (coin(rng))
        result.add("x", random_string(rng));
      else
        result.add("y", random_number(rng));
      if (coin(rng)) result.add("z", random_number(rng));
    }
    return result;
  }

  // (choice(c, d), annotation*)*
  generated_document
  choice_group_document(random_engine& rng) {
    generated_document result;
    for (std::size_t i = random_in(rng, 1, 4); i > 0; --i) {
      if (coin(rng))
        result.add("c", random_string(rng));
      else
        result.add("d", random_number(rng));
      for (std::size_t j = random_in(rng, 0, 3); j > 0; --j)
        result.add("annotation", random_string(rng));
    }
    return result;
  }

  // (a, any)*: one to three elements of any name follow each a.
  generated_document
  wildcard_document(random_engine& rng) {
    static const std::vector<std::string> names = {"q", "r", "s"};
    generated_document result;
    for (std::size_t i = random_in(rng, 1, 3); i > 0; --i) {
      result.add("a", random_string(rng));
      for (std::size_t j = random_in(rng, 1, 3); j > 0; --j) {
        // The writer of an any_element gives the namespace with a prefix.
        const auto& name = names[random_in(rng, 0, names.size() - 1)];
        const auto text = random_word(rng);
        result.document += element_text(name, text);
        result.expected += "<ns0:" + name + " xmlns:ns0=\"urn:r\">" + text +
                           "</ns0:" + name + ">";
      }
    }
    return result;
  }

  // The members a and b? in a random order.  The first member of a
  // repetition is a member of the repetition before it: the reader starts a
  // new repetition when a member comes twice, so the document is not
  // ambiguous.  The writer gives the members in the order of the schema.
  generated_document
  all_document(random_engine& rng) {
    generated_document result;
    std::vector<std::string> previous;
    for (std::size_t i = random_in(rng, 0, 4); i > 0; --i) {
      std::vector<std::string> members = {"a"};
      if (coin(rng)) members.push_back("b");
      std::vector<std::string> order;
      do {
        order = members;
        std::shuffle(order.begin(), order.end(), rng);
      } while (!previous.empty() && std::find(previous.begin(), previous.end(),
                                              order.front()) == previous.end());
      const auto a_text = random_string(rng);
      const auto b_text = random_number(rng);
      for (const auto& member : order)
        result.document += element_text(
            member, member == "a" ? a_text.document : b_text.document);
      result.expected += element_text("a", a_text.written);
      if (members.size() == 2)
        result.expected += element_text("b", b_text.written);
      previous = members;
    }
    return result;
  }

  // (a, c*) of xs:all, repeated.  A repeating member does not start a
  // repetition, so every repetition after the first starts with a.  In the
  // first repetition a is anywhere among the c elements.  The writer gives a,
  // then the c elements.
  generated_document
  all_repeating_member_document(random_engine& rng) {
    generated_document result;
    for (std::size_t i = random_in(rng, 0, 4); i > 0; --i) {
      const auto a_text = random_string(rng);
      std::vector<text_value> c_texts;
      for (std::size_t j = random_in(rng, 0, 3); j > 0; --j)
        c_texts.push_back(random_string(rng));
      const bool first_repetition = result.document.empty();
      const std::size_t a_position =
          first_repetition ? random_in(rng, 0, c_texts.size()) : 0;
      for (std::size_t j = 0; j <= c_texts.size(); ++j) {
        if (j == a_position)
          result.document += element_text("a", a_text.document);
        if (j < c_texts.size())
          result.document += element_text("c", c_texts[j].document);
      }
      result.expected += element_text("a", a_text.written);
      for (const auto& c_text : c_texts)
        result.expected += element_text("c", c_text.written);
    }
    return result;
  }

  // (a, choice(x, y)?)* and (a, choice(x, y)*)*: every repetition starts
  // with a.  The optional choice has one element, the repeated choice has
  // none to three.
  generated_document
  choice_cardinality_document(random_engine& rng, bool repeated) {
    generated_document result;
    for (std::size_t i = random_in(rng, 0, 4); i > 0; --i) {
      result.add("a", random_string(rng));
      const std::size_t count =
          repeated ? random_in(rng, 0, 3) : random_in(rng, 0, 1);
      for (std::size_t j = 0; j < count; ++j) {
        if (coin(rng))
          result.add("x", random_string(rng));
        else
          result.add("y", random_number(rng));
      }
    }
    return result;
  }

  generated_document
  optional_choice_document(random_engine& rng) {
    return choice_cardinality_document(rng, false);
  }

  generated_document
  repeated_choice_document(random_engine& rng) {
    return choice_cardinality_document(rng, true);
  }

  struct property_shape {
    std::string name;
    std::string schema_text;
    std::function<generated_document(random_engine&)> generate;
  };

  // The program reads one document on each line of the standard input, and
  // writes one line for each of them: the written document, followed by
  // " FAIL" when the second reading differs from the first.
  const std::string property_program =
      "std::string line;\n"
      "while (std::getline(std::cin, line)) {\n"
      "  xb::expat_reader reader(line);\n  reader.read();\n"
      "  auto first = r::read_t(reader);\n"
      "  std::ostringstream os;\n  {\n"
      "    xb::ostream_writer writer(os);\n"
      "    writer.start_element(xb::qname{\"urn:r\", \"t\"});\n"
      "    writer.namespace_declaration(\"\", \"urn:r\");\n"
      "    r::write_t(first, writer);\n    writer.end_element();\n  }\n"
      "  xb::expat_reader again(os.str());\n  again.read();\n"
      "  auto second = r::read_t(again);\n"
      "  std::cout << os.str() << (second == first ? \"\" : \" FAIL\")"
      " << \"\\n\";\n}\nreturn 0;";

  std::vector<std::string>
  read_lines(const fs::path& path) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);)
      lines.push_back(line);
    return lines;
  }

} // namespace

TEST_CASE("the reader and the writer of a repeated group: document, items, "
          "document, items",
          "[codegen][compile][occurrence][run][property]") {
  // The seed is 20260101 unless the environment variable names another one.
  const char* const seed_text = std::getenv("XB_PROPERTY_SEED");
  const unsigned seed = seed_text != nullptr
                            ? static_cast<unsigned>(std::stoul(seed_text))
                            : 20260101u;
  std::cerr << "property test of the repeated groups: seed " << seed << "\n";
  INFO("seed " << seed);

  const std::vector<property_shape> shapes = {
      {"top_sequence", repeat_top_sequence_schema, top_sequence_document},
      {"group_reference", repeat_group_reference_schema, top_sequence_document},
      {"choice_group", repeat_choice_group_schema, choice_group_document},
      {"wildcard", repeat_wildcard_schema, wildcard_document},
      {"nested_sequence", repeat_nested_sequence_schema,
       nested_sequence_document},
      {"inner_repeat", repeat_inner_repeat_schema, inner_repeat_document},
      {"all", repeat_all_schema, all_document},
      {"choice", repeat_choice_schema, choice_document},
      {"all_repeating_member", repeat_all_repeating_member_schema,
       all_repeating_member_document},
      {"optional_choice", repeat_choice_cardinality_schema("minOccurs=\"0\""),
       optional_choice_document},
      {"repeated_choice",
       repeat_choice_cardinality_schema("minOccurs=\"0\" "
                                        "maxOccurs=\"unbounded\""),
       repeated_choice_document},
  };
  constexpr std::size_t document_count = 200;

  for (const auto& shape : shapes) {
    INFO("shape " << shape.name);
    random_engine rng(seed);
    const std::string head = "<t xmlns=\"urn:r\">";
    std::vector<std::string> expected;
    const auto dir = fs::temp_directory_path() / ("xb_property_" + shape.name);
    fs::remove_all(dir);
    fs::create_directories(dir);
    {
      std::ofstream input(dir / "input.txt");
      for (std::size_t i = 0; i < document_count; ++i) {
        const auto generated = shape.generate(rng);
        input << head << generated.document << "</t>\n";
        // The writer gives an empty element for a document without content.
        expected.push_back(generated.expected.empty()
                               ? "<t xmlns=\"urn:r\"/>"
                               : head + generated.expected + "</t>");
      }
    }

    auto files = generate_from_text(shape.schema_text);
    REQUIRE(files.size() == 1);
    REQUIRE(build_program(files, property_program, dir / "program"));
    const auto command = (dir / "program" / "test_exe").string() + " < " +
                         (dir / "input.txt").string() + " > " +
                         (dir / "output.txt").string();
    REQUIRE(std::system(command.c_str()) == 0);

    const auto actual = read_lines(dir / "output.txt");
    REQUIRE(actual.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i)
      CHECK(actual[i] == expected[i]);
    fs::remove_all(dir);
  }
}

TEST_CASE("generate from complex type with simple content facets compiles",
          "[codegen][compile][facet]") {
  schema s;
  s.set_target_namespace("http://example.com/facet");

  std::string xs = "http://www.w3.org/2001/XMLSchema";

  facet_set facets;
  facets.min_inclusive = "0";
  facets.max_inclusive = "999";

  content_type ct(
      content_kind::simple,
      simple_content{qname{xs, "int"}, derivation_method::restriction, facets});

  s.add_complex_type(
      complex_type(qname{"http://example.com/facet", "PriceType"}, false, false,
                   std::move(ct),
                   {attribute_use{qname{"", "currency"}, qname{xs, "string"},
                                  true, std::nullopt, std::nullopt}}));

  schema_set ss;
  ss.add(std::move(s));
  ss.resolve();

  auto types = type_map::defaults();
  codegen gen(ss, types);
  auto files = gen.generate();

  REQUIRE(files.size() == 1);
  CHECK(compile_generated_files(files, "facet_simple_content_compile"));
}

namespace {

  // Elements with a simple type that is not built in: an enumeration (one,
  // repeated, optional), a restriction of an enumeration, a union with an
  // enumeration member, and the simple content of an enumeration (issue 46).
  const char* const enum_element_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:simpleType name="Phase"><xs:restriction base="xs:string">
    <xs:enumeration value="start"/><xs:enumeration value="stop"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="Step"><xs:restriction base="Phase"/></xs:simpleType>
  <xs:simpleType name="Size"><xs:union memberTypes="xs:int Phase"/>
  </xs:simpleType>
  <xs:complexType name="Tagged"><xs:simpleContent>
    <xs:extension base="Phase"><xs:attribute name="n" type="xs:int"/>
    </xs:extension>
  </xs:simpleContent></xs:complexType>
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="p" type="Phase"/>
    <xs:element name="ps" type="Phase" maxOccurs="unbounded"/>
    <xs:element name="maybe" type="Phase" minOccurs="0"/>
    <xs:element name="step" type="Step"/>
    <xs:element name="u" type="Size"/>
    <xs:element name="tag" type="Tagged"/>
  </xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";

  // Enumeration elements in each kind of choice branch: an element, a
  // repeated element, a reference to a global element, and a group of the
  // choice (issue 46).
  const char* const enum_choice_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:simpleType name="Phase"><xs:restriction base="xs:string">
    <xs:enumeration value="start"/><xs:enumeration value="stop"/>
  </xs:restriction></xs:simpleType>
  <xs:element name="g" type="Phase"/>
  <xs:group name="G"><xs:choice><xs:element name="h" type="Phase"/>
  </xs:choice></xs:group>
  <xs:complexType name="T"><xs:sequence>
    <xs:choice><xs:element name="a" type="Phase"/>
      <xs:element name="b" type="xs:int"/></xs:choice>
    <xs:choice><xs:element name="c" type="Phase" maxOccurs="unbounded"/>
      <xs:element name="d" type="xs:int"/></xs:choice>
    <xs:choice><xs:element ref="g"/><xs:element name="e" type="xs:int"/>
    </xs:choice>
    <xs:choice><xs:group ref="G"/><xs:element name="f" type="xs:int"/>
    </xs:choice>
  </xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";

  // An element with an enumeration type alternative (issue 46).
  const char* const enum_alternative_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:simpleType name="Phase"><xs:restriction base="xs:string">
    <xs:enumeration value="start"/><xs:enumeration value="stop"/>
  </xs:restriction></xs:simpleType>
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="v" type="xs:anySimpleType">
      <xs:alternative test="@kind = 'n'" type="xs:int"/>
      <xs:alternative type="Phase"/>
    </xs:element>
  </xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";

  // An element with built-in type alternatives.
  const char* const builtin_alternative_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="v" type="xs:anySimpleType">
      <xs:alternative test="@kind = 'n'" type="xs:int"/>
      <xs:alternative type="xs:string"/>
    </xs:element>
  </xs:sequence></xs:complexType>
  <xs:element name="t" type="T"/>
</xs:schema>)";

} // namespace

TEST_CASE("an element with an enumeration type alternative: the reader links "
          "and reads the value",
          "[codegen][compile][run][cta]") {
  auto files = generate_from_text(enum_alternative_schema);
  REQUIRE(files.size() == 1);
  const std::string body =
      "xb::expat_reader reader(R\"xml(<t "
      "xmlns=\"urn:r\"><v>stop</v></t>)xml\");"
      "\n reader.read();\n auto v = r::read_t(reader);\n"
      " if (!std::holds_alternative<r::phase>(v.v) ||"
      " std::get<r::phase>(v.v) != r::phase::stop) return 1;\n"
      " xb::expat_reader other(R\"xml(<t xmlns=\"urn:r\"><v kind=\"n\">3</v>"
      "</t>)xml\");\n other.read();\n auto n = r::read_t(other);\n"
      " if (!std::holds_alternative<int32_t>(n.v) ||"
      " std::get<int32_t>(n.v) != 3) return 2;\n return 0;";
  CHECK(compile_and_run(files, body, "enum_alternative_run") == 0);

  // The writer writes the value of a simple alternative as the text of one
  // element.
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\"><v>stop</v></t>",
                               " if (std::get<r::phase>(v.v) != r::phase::stop)"
                               " return 1;",
                               "<v>stop</v></t>"),
            "enum_alternative_round_trip") == 0);
}

TEST_CASE("an element with a built-in type alternative: the writer writes "
          "one element",
          "[codegen][compile][run][cta]") {
  auto files = generate_from_text(builtin_alternative_schema);
  REQUIRE(files.size() == 1);
  const std::string write_int =
      "r::t value;\n value.v = int32_t{3};\n std::ostringstream os;\n {\n"
      "  xb::ostream_writer writer(os);\n"
      "  writer.start_element(xb::qname{\"urn:r\", \"t\"});\n"
      "  writer.namespace_declaration(\"\", \"urn:r\");\n"
      "  r::write_t(value, writer);\n  writer.end_element();\n }\n"
      " return os.str().find(\"><v>3</v></t>\") == std::string::npos ? 1 : 0;";
  CHECK(compile_and_run(files, write_int, "int_alternative_write") == 0);
}

TEST_CASE("an enumeration element in a choice: the reader links and the "
          "value survives a round trip",
          "[codegen][compile][run]") {
  auto files = generate_from_text(enum_choice_schema);
  REQUIRE(files.size() == 1);
  const std::string elements =
      "<a>stop</a><c>start</c><c>stop</c><g>stop</g><f>3</f>";
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\">" + elements + "</t>", "",
                               elements),
            "enum_choice_run") == 0);

  // The writer does not write an element of a group in a choice (issue 48),
  // so this part checks only the reader.
  const std::string read_group_element =
      "xb::expat_reader reader(R\"xml(<t xmlns=\"urn:r\"><a>stop</a>"
      "<c>start</c><g>stop</g><h>start</h></t>)xml\");\n"
      " reader.read();\n auto v = r::read_t(reader);\n"
      " if (!std::holds_alternative<r::phase>(v.choice_4) ||"
      " std::get<r::phase>(v.choice_4) != r::phase::start) return 1;\n"
      " return 0;";
  CHECK(compile_and_run(files, read_group_element, "enum_choice_group_run") ==
        0);
}

TEST_CASE("an element with an enumeration or a union type: the reader links "
          "and reads the value",
          "[codegen][compile][run]") {
  auto files = generate_from_text(enum_element_schema);
  REQUIRE(files.size() == 1);
  const std::string checks =
      " if (v.p != r::phase::start) return 1;\n"
      " if (v.ps.size() != 2 || v.ps[0] != r::phase::stop ||"
      " v.ps[1] != r::phase::start) return 2;\n"
      " if (!v.maybe || *v.maybe != r::phase::stop) return 3;\n"
      " if (v.step_ != r::phase::stop) return 4;\n"
      " if (!std::holds_alternative<r::phase>(v.u) ||"
      " std::get<r::phase>(v.u) != r::phase::stop) return 5;\n"
      " if (v.tag.value != r::phase::start || v.tag.n != 7) return 6;";
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><p>start</p><ps>stop</ps><ps>start</ps>"
                "<maybe>stop</maybe><step>stop</step><u>stop</u>"
                "<tag n=\"7\">start</tag></t>",
                checks,
                "<p>start</p><ps>stop</ps><ps>start</ps><maybe>stop</maybe>"
                "<step>stop</step><u>stop</u>"),
            "enum_element_run") == 0);

  // Law: read(write(v)) == v, for each enumerator in each field, for union
  // values of each member (with the limits of xs:int), and for each count
  // of the repeated and the optional element.  One program checks all
  // 720 values.
  const std::string all_values =
      " const r::phase all[] = {r::phase::start, r::phase::stop};\n"
      " const r::t::u_type unions[] = {int32_t{0}, INT32_MIN, INT32_MAX,"
      " r::phase::start, r::phase::stop};\n"
      " const std::optional<r::phase> maybes[] = {std::nullopt,"
      " r::phase::start, r::phase::stop};\n"
      " for (auto p : all) for (auto s : all) for (const auto& m : maybes)\n"
      " for (std::size_t len = 1; len <= 3; ++len) for (const auto& u : unions)"
      "\n for (auto tv : all) for (int with_n = 0; with_n < 2; ++with_n) {\n"
      "  r::t v;\n  v.p = p;\n  v.step_ = s;\n  v.maybe = m;\n  v.u = u;\n"
      "  for (std::size_t i = 0; i < len; ++i) v.ps.push_back(all[i % 2]);\n"
      "  v.tag.value = tv;\n  if (with_n) v.tag.n = 7;\n"
      "  std::ostringstream os;\n  {\n"
      "   xb::ostream_writer writer(os);\n"
      "   writer.start_element(xb::qname{\"urn:r\", \"t\"});\n"
      "   writer.namespace_declaration(\"\", \"urn:r\");\n"
      "   r::write_t(v, writer);\n   writer.end_element();\n  }\n"
      "  xb::expat_reader reader(os.str());\n  reader.read();\n"
      "  if (!(r::read_t(reader) == v)) {\n"
      "   std::cerr << os.str() << '\\n';\n   return 1;\n  }\n }\n"
      " return 0;";
  CHECK(compile_and_run(files, all_values, "enum_element_all_values") == 0);
}

// -- The bindings of the global elements: a driver reads, writes and reads
// again a document of any global element ---------------------------------

namespace {

  const std::string binding_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           targetNamespace="urn:b" elementFormDefault="qualified">
  <xs:complexType name="Named"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
    <xs:element name="b" type="xs:int" minOccurs="0"/>
  </xs:sequence><xs:attribute name="id" type="xs:string"/></xs:complexType>
  <xs:simpleType name="Side"><xs:restriction base="xs:string">
    <xs:enumeration value="Buy"/><xs:enumeration value="Sell"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="Either"><xs:union memberTypes="xs:int Side"/>
  </xs:simpleType>
  <xs:element name="named" type="Named"/>
  <xs:element name="anon"><xs:complexType><xs:sequence>
    <xs:element name="x" type="xs:string"/>
  </xs:sequence></xs:complexType></xs:element>
  <xs:element name="num" type="xs:int"/>
  <xs:element name="side" type="Side"/>
  <xs:element name="either" type="Either"/>
  <xs:element name="shape" type="Named" abstract="true"/>
  <xs:element name="code"><xs:simpleType><xs:restriction base="xs:string">
    <xs:maxLength value="3"/></xs:restriction></xs:simpleType></xs:element>
  <xs:simpleType name="Percent"><xs:restriction base="xs:int">
    <xs:minInclusive value="0"/><xs:maxInclusive value="100"/>
  </xs:restriction></xs:simpleType>
  <xs:element name="percent" type="Percent"/>
  <xs:simpleType name="SellOnly"><xs:restriction base="Side">
    <xs:enumeration value="Sell"/></xs:restriction></xs:simpleType>
  <xs:element name="sellonly" type="SellOnly"/>
  <xs:simpleType name="IntOrString"><xs:union memberTypes="xs:int xs:string"/>
  </xs:simpleType>
  <xs:element name="intorstring" type="IntOrString"/>
</xs:schema>)";

  // The schema of the elements without a namespace.
  const std::string binding_plain_schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="Rec"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
  </xs:sequence></xs:complexType>
  <xs:element name="rec" type="Rec"/>
  <xs:element name="plain" type="xs:int"/>
</xs:schema>)";

  // The documents of the global elements, by local name.  An element can
  // have more than one document.
  using binding_document_list =
      std::vector<std::pair<std::string, std::string>>;

  const binding_document_list binding_documents = {
      {"named", "<named xmlns=\"urn:b\" id=\"i\"><a>t</a><b>5</b></named>"},
      {"named", "<named xmlns=\"urn:b\"><a>t</a></named>"},
      {"anon", "<anon xmlns=\"urn:b\"><x>y</x></anon>"},
      {"num", "<num xmlns=\"urn:b\">42</num>"},
      {"side", "<side xmlns=\"urn:b\">Sell</side>"},
      {"either", "<either xmlns=\"urn:b\">Buy</either>"},
      {"either", "<either xmlns=\"urn:b\">7</either>"},
      {"code", "<code xmlns=\"urn:b\">abc</code>"},
      {"percent", "<percent xmlns=\"urn:b\">99</percent>"},
      {"sellonly", "<sellonly xmlns=\"urn:b\">Sell</sellonly>"},
      {"intorstring", "<intorstring xmlns=\"urn:b\">5</intorstring>"},
      {"intorstring", "<intorstring xmlns=\"urn:b\">text</intorstring>"}};

  const binding_document_list binding_plain_documents = {
      {"rec", "<rec><a>t</a></rec>"}, {"plain", "<plain>7</plain>"}};

  // The main function: for each document, reads the document with the
  // binding of its element, writes the value, reads the written text and
  // compares the two values.  Each document has its own exit code: the
  // number of the document, in the order of `documents`.
  // A condition on the value that the binding reads from a document, by
  // the text of the document.  The condition uses the variable `value`.
  using binding_value_checks = std::map<std::string, std::string>;

  std::string
  binding_program(const std::vector<element_binding>& bindings,
                  const binding_document_list& documents,
                  const binding_value_checks& value_checks = {}) {
    std::string body;
    int number = 0;
    for (const auto& [name, document] : documents) {
      ++number;
      for (const auto& binding : bindings) {
        if (name != binding.name.local_name()) continue;
        const auto check = value_checks.find(document);
        const std::string value_check =
            check == value_checks.end()
                ? std::string()
                : "  if (!(" + check->second + ")) return " +
                      std::to_string(100 + number) + ";\n";
        // The block reads the document, writes the value (the writer
        // is empty), and reads the written text.
        body += " {\n  const " + binding.cpp_type +
                " value = [&] {\n"
                "   xb::expat_reader reader(R\"xml(" +
                document + ")xml\");\n   reader.read();\n   return " +
                binding.read_expression + ";\n  }();\n" + value_check +
                "  std::ostringstream os;\n  {\n"
                "   xb::ostream_writer writer(os);\n   " +
                binding.write_statements +
                "\n  }\n"
                "  xb::expat_reader reader(os.str());\n  reader.read();\n"
                "  if (!(" +
                binding.read_expression +
                " == value)) {\n"
                "   std::cerr << os.str() << '\\n';\n   return " +
                std::to_string(number) + ";\n  }\n }\n";
      }
    }
    return body + " return 0;";
  }

  std::size_t
  distinct_names(const binding_document_list& documents) {
    std::set<std::string> names;
    for (const auto& document : documents)
      names.insert(document.first);
    return names.size();
  }

  // Generates the code of `schema`, and runs the round trip of each
  // document.
  int
  run_binding_round_trip(const std::vector<std::string>& schemas,
                         const binding_document_list& documents,
                         const std::string& header, const std::string& label,
                         std::size_t bindings_expected,
                         const binding_value_checks& value_checks = {}) {
    schema_set ss;
    for (const auto& text : schemas) {
      expat_reader reader(text);
      schema_parser parser;
      ss.add(parser.parse(reader));
    }
    ss.resolve();
    auto types = type_map::defaults();
    codegen gen(ss, types);
    auto files = gen.generate();
    const auto bindings = gen.element_bindings();
    CHECK(bindings.size() == bindings_expected);
    CHECK(bindings.size() == distinct_names(documents));
    for (const auto& binding : bindings)
      CHECK(binding.header == header);
    return compile_and_run(
        files, binding_program(bindings, documents, value_checks), label);
  }

  int
  run_binding_round_trip(const std::string& schema,
                         const binding_document_list& documents,
                         const std::string& header, const std::string& label,
                         std::size_t bindings_expected,
                         const binding_value_checks& value_checks = {}) {
    return run_binding_round_trip(std::vector<std::string>{schema}, documents,
                                  header, label, bindings_expected,
                                  value_checks);
  }

} // namespace

TEST_CASE("the bindings of the global elements read and write each element",
          "[codegen][compile][run][binding]") {
  // The abstract element "shape" has no binding.
  CHECK(run_binding_round_trip(binding_schema, binding_documents, "b.hpp",
                               "element_bindings", 9) == 0);
}

TEST_CASE("the bindings of global elements without a namespace read and "
          "write each element",
          "[codegen][compile][run][binding]") {
  CHECK(run_binding_round_trip(binding_plain_schema, binding_plain_documents,
                               "generated.hpp", "element_bindings_plain",
                               2) == 0);
}

TEST_CASE("the bindings of a schema with only a simple global element "
          "compile with the generated header alone",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="n" type="xs:int"/>
</xs:schema>)";
  CHECK(run_binding_round_trip(schema, {{"n", "<n>5</n>"}}, "generated.hpp",
                               "element_bindings_only_simple", 1) == 0);
}

// Part 1 section 4.2.6 (the import of a namespace) and section 3.16.2.4
// (the member types of a union): a type from the imported namespace is
// usable as the type of an element, and as the member of a union.
TEST_CASE("the bindings of elements with types from an imported namespace "
          "read and write each element",
          "[codegen][compile][run][binding]") {
  const std::string schema_a = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:a"
           targetNamespace="urn:a" elementFormDefault="qualified">
  <xs:complexType name="A"><xs:sequence>
    <xs:element name="x" type="xs:string"/>
  </xs:sequence></xs:complexType>
  <xs:simpleType name="Color"><xs:restriction base="xs:string">
    <xs:enumeration value="red"/><xs:enumeration value="green"/>
  </xs:restriction></xs:simpleType>
</xs:schema>)";
  const std::string schema_b = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:b"
           xmlns:a="urn:a" targetNamespace="urn:b"
           elementFormDefault="qualified">
  <xs:import namespace="urn:a"/>
  <xs:simpleType name="Mix"><xs:union memberTypes="a:Color xs:int"/>
  </xs:simpleType>
  <xs:element name="ea" type="a:A"/>
  <xs:element name="ec" type="a:Color"/>
  <xs:element name="em" type="Mix"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"ea", "<ea xmlns=\"urn:b\"><x xmlns=\"urn:a\">t</x></ea>"},
      {"ec", "<ec xmlns=\"urn:b\">red</ec>"},
      {"em", "<em xmlns=\"urn:b\">red</em>"},
      {"em", "<em xmlns=\"urn:b\">3</em>"}};
  CHECK(run_binding_round_trip({schema_a, schema_b}, documents, "b.hpp",
                               "element_bindings_import", 3) == 0);
}

// Part 1 section 3.3.4.3 clause 3.2.3: a nillable element with xsi:nil
// true has no content and is valid.
// Known defect: issue 76 of ISSUES.org.
TEST_CASE("the binding of a nillable global element of a simple type reads "
          "and writes the nil value and a value",
          "[codegen][compile][run][binding][!shouldfail]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="n" type="xs:int" nillable="true"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"n", "<n xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
            " xsi:nil=\"true\"/>"},
      {"n", "<n>5</n>"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_nillable_simple", 1) == 0);
}

TEST_CASE("the binding of a nillable global element of a complex type reads "
          "and writes the nil value and a value",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="R"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
  </xs:sequence></xs:complexType>
  <xs:element name="r" type="R" nillable="true"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"r", "<r xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
            " xsi:nil=\"true\"/>"},
      {"r", "<r><a>t</a></r>"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_nillable_complex", 1) == 0);
}

// Part 1 section 3.3.4.3 clause 5.1 and section 3.3.5.5: an element without
// content has the value of the value constraint.
// Known defect: issue 78 of ISSUES.org.
TEST_CASE("the binding of a global element with a default value reads the "
          "default of an empty element",
          "[codegen][compile][run][binding][!shouldfail]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="d" type="xs:int" default="5"/>
</xs:schema>)";
  const binding_document_list documents = {{"d", "<d/>"}, {"d", "<d>6</d>"}};
  const binding_value_checks checks = {{documents[0].second, "value == 5"},
                                       {documents[1].second, "value == 6"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_default", 1, checks) == 0);
}

// Known defect: issue 79 of ISSUES.org.
TEST_CASE("the binding of a global element with a fixed value reads the "
          "fixed value of an empty element",
          "[codegen][compile][run][binding][!shouldfail]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:simpleType name="Color"><xs:restriction base="xs:string">
    <xs:enumeration value="red"/><xs:enumeration value="green"/>
  </xs:restriction></xs:simpleType>
  <xs:element name="f" type="Color" fixed="green"/>
</xs:schema>)";
  const binding_document_list documents = {{"f", "<f/>"},
                                           {"f", "<f>green</f>"}};
  const binding_value_checks checks = {
      {documents[0].second, "value == color::green"},
      {documents[1].second, "value == color::green"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_fixed", 1, checks) == 0);
}

// Part 1 section 3.16.2.4 case 1(b) and case 2, Part 2 section 2.4.1.3: the
// member types of a union come from memberTypes, from simpleType children,
// or from the base type of a restriction.
TEST_CASE("the bindings of elements with union types in each form read and "
          "write each member",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:simpleType name="Tag"><xs:restriction base="xs:string">
    <xs:enumeration value="ab"/><xs:enumeration value="cd"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="U"><xs:union memberTypes="xs:int Tag"/></xs:simpleType>
  <xs:element name="anon"><xs:simpleType>
    <xs:union memberTypes="xs:int xs:boolean"/></xs:simpleType></xs:element>
  <xs:element name="kids"><xs:simpleType><xs:union>
    <xs:simpleType><xs:restriction base="xs:string">
      <xs:enumeration value="a"/></xs:restriction></xs:simpleType>
    <xs:simpleType><xs:restriction base="xs:int">
      <xs:maxInclusive value="9"/></xs:restriction></xs:simpleType>
  </xs:union></xs:simpleType></xs:element>
</xs:schema>)";
  const binding_document_list documents = {{"anon", "<anon>7</anon>"},
                                           {"anon", "<anon>true</anon>"},
                                           {"kids", "<kids>a</kids>"},
                                           {"kids", "<kids>4</kids>"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_unions", 2) == 0);
}

// Part 2 section 4.3.4 (pattern) applies to a restriction of a union.
// Known defect: issue 80 of ISSUES.org.
TEST_CASE("the bindings of an element with a restriction of a union read and "
          "write each member",
          "[codegen][compile][run][binding][!shouldfail]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:simpleType name="Tag"><xs:restriction base="xs:string">
    <xs:enumeration value="ab"/><xs:enumeration value="cd"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="U"><xs:union memberTypes="xs:int Tag"/></xs:simpleType>
  <xs:simpleType name="PU"><xs:restriction base="U">
    <xs:pattern value="[0-9]+|ab"/></xs:restriction></xs:simpleType>
  <xs:element name="pat" type="PU"/>
</xs:schema>)";
  const binding_document_list documents = {{"pat", "<pat>12</pat>"},
                                           {"pat", "<pat>ab</pat>"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_union_pattern", 1) == 0);
}

// Part 1 section 3.3.4.1 (the type table) and section 3.3.4.4 clause 2: the
// governing type of an element is not always its declared type.
TEST_CASE("the bindings of elements with a type alternative read and write "
          "each alternative",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:g"
           targetNamespace="urn:g" elementFormDefault="qualified">
  <xs:complexType name="Base"><xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:complexType name="Other">
    <xs:sequence><xs:element name="y" type="xs:string"/></xs:sequence>
    <xs:attribute name="kind" type="xs:string"/>
  </xs:complexType>
  <xs:element name="veh" type="Base">
    <xs:alternative test="@kind = 'o'" type="Other"/>
    <xs:alternative type="Base"/>
  </xs:element>
</xs:schema>)";
  const binding_document_list documents = {
      {"veh", "<veh xmlns=\"urn:g\" kind=\"o\"><y>t</y></veh>"},
      {"veh", "<veh xmlns=\"urn:g\" kind=\"b\"/>"}};
  CHECK(run_binding_round_trip(schema, documents, "g.hpp",
                               "element_bindings_alternative", 1) == 0);
}

TEST_CASE("the bindings of an element with an abstract type read and write "
          "an instance of a derived type",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="Root" abstract="true"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
  </xs:sequence></xs:complexType>
  <xs:complexType name="Derived"><xs:complexContent>
    <xs:extension base="Root"><xs:sequence>
      <xs:element name="b" type="xs:int"/>
    </xs:sequence></xs:extension></xs:complexContent></xs:complexType>
  <xs:element name="shape" type="Root"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"shape", "<shape xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
                " xsi:type=\"Derived\"><a>t</a><b>5</b></shape>"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_abstract_type", 1) == 0);
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
