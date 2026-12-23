#include "../suite_common/testing/scratch_directory.hpp"
#include "schema_examples.hpp"
// GCC emits a false -Wmaybe-uninitialized when particle values (whose
// variant includes std::unique_ptr<model_group>) are emplaced/pushed
// into containers at -O3. The analyzer traces destruction through the
// inactive unique_ptr arm. Matched by the pop at EOF.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

#include "../suite_common/suite/xml_difference.hpp"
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
  const suite::testing::scratch_directory scratch;
  auto tmp_dir = scratch.path() / ("xb_test_" + test_name);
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

  // Compiles the generated `files` with a main function that holds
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
      if (main_body.find("xml_test::difference") != std::string::npos)
        out << "#include \""
            << (fs::path(__FILE__).parent_path() /
                "../suite_common/suite/xml_difference.hpp")
                   .string()
            << "\"\n";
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
    std::string sources;
    for (const auto& file : files)
      if (file.kind == file_kind::source)
        sources += " " + (tmp_dir / file.filename).string();
    const std::string compile =
        "c++ -std=c++20 " + sanitizer_flags + "-I" + tmp_dir.string() + " -I" +
        STRINGIFY(XB_INCLUDE_DIR) + " -o " + exe + " " +
        (tmp_dir / "main.cpp").string() + sources + " " +
        STRINGIFY(XB_LIB_FILE) + " -lexpat " + extra_link_flags + " 2>&1";
    return std::system(compile.c_str()) == 0;
  }

  // Compiles the generated `files` with a main function that holds
  // `main_body`, runs the program, and gives its exit status (or -1 when
  // the compiler fails).
  int
  compile_and_run(const std::vector<cpp_file>& files,
                  const std::string& main_body, const std::string& test_name,
                  const std::string& extra_link_flags = "") {
    const suite::testing::scratch_directory scratch;
    auto tmp_dir = scratch.path() / ("xb_run_" + test_name);
    int status = -1;
    if (build_program(files, main_body, tmp_dir, extra_link_flags)) {
      const int raw = std::system((tmp_dir / "test_exe").string().c_str());
      status = WIFEXITED(raw) ? WEXITSTATUS(raw) : -1;
    }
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
  const suite::testing::scratch_directory scratch;
  const auto dir = scratch.path() / "xb_run_grammar_header";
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

TEST_CASE("unsupported assertion stops generation for codegen_compile",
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
  CHECK_THROWS_AS(gen.generate(), std::invalid_argument);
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

  const std::string conditional_group_schema = repeat_schema_head + R"(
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

  // Both branches of a referenced group must survive serialization.
  CHECK(compile_and_run(
            files,
            round_trip_program(
                "<t xmlns=\"urn:r\"><h1>true</h1><e2><s>8</s></e2></t>",
                " if (v.group.size() != 2) return 1;\n"
                " if (v.group[0].choice.index() != 4 ||"
                " std::get<4>(v.group[0].choice) != true) return 2;\n"
                " if (v.group[1].choice.index() != 5 ||"
                " std::get<5>(v.group[1].choice).s != 8) return 3;\n",
                "<h1>true</h1><e2><s>8</s></e2>"),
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

TEST_CASE("a repeated group retains conditional values in their repetition",
          "[codegen][compile][group_runtime]") {
  auto files = generate_from_text(conditional_group_schema);
  CHECK(
      compile_and_run(
          files,
          round_trip_program(
              R"(<t xmlns="urn:r"><item k="1"><x>hi</x></item><item k="2"/></t>)",
              R"(if(v.group.size()!=1 || std::get<0>(v.group[0].item[0]).x!="hi" || std::get<1>(v.group[0].item[1]).k!="2") return 1;)",
              R"(<item k="1"><x>hi</x></item><item k="2"/>)"),
          "conditional_group") == 0);
}

TEST_CASE("a repeated group retains nested sequences, substitutions and "
          "distinct wildcards",
          "[codegen][compile][group_runtime]") {
  auto files = generate_from_text(
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r" targetNamespace="urn:r" elementFormDefault="qualified">
 <xs:group name="G"><xs:sequence><xs:element name="key" type="xs:int"/></xs:sequence></xs:group>
 <xs:element name="shape" type="xs:string" abstract="true"/>
 <xs:element name="circle" type="xs:string" substitutionGroup="shape"/>
 <xs:element name="square" type="xs:string" substitutionGroup="shape"/>
 <xs:complexType name="T"><xs:sequence maxOccurs="unbounded">
   <xs:sequence><xs:group ref="G"/></xs:sequence>
   <xs:element ref="shape"/>
   <xs:any namespace="urn:first" processContents="skip"/>
   <xs:any namespace="urn:second" processContents="skip"/>
 </xs:sequence></xs:complexType>
</xs:schema>
)");
  CHECK(
      compile_and_run(
          files,
          round_trip_program(
              R"(<t xmlns="urn:r" xmlns:a="urn:first" xmlns:b="urn:second"><key>1</key><circle>x</circle><a:p/><b:q/><key>2</key><square>y</square><a:u/><b:v/></t>)",
              R"(if(v.group.size()!=2 || v.group[0].shape.index()!=0 || v.group[1].shape.index()!=1 || v.group[1].key!=2 || v.group[0].any.at(0).name().local_name()!="p" || v.group[1].any_2.at(0).name().local_name()!="v") return 1;)",
              "<key>2</key><square>y</square>"),
          "nested_group") == 0);
}

TEST_CASE("inherited patterns use the generated enum formatter",
          "[codegen][compile][bounds]") {
  auto files = generate_from_text(repeat_schema_head + R"(
  <xs:simpleType name="Letter"><xs:restriction base="xs:string"><xs:pattern value="[A-Z]"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Code"><xs:restriction base="Letter"><xs:enumeration value="A"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Alias"><xs:restriction base="Code"/></xs:simpleType></xs:schema>)");
  CHECK(compile_and_run(
            files,
            "return r::validate_alias(r::code_from_string(\"A\")) ? 0 : 1;",
            "enum_pattern") == 0);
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
        const auto& name = names[random_in(rng, 0, names.size() - 1)];
        const auto text = random_word(rng);
        result.document += element_text(name, text);
        result.expected += element_text(name, text);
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
    const suite::testing::scratch_directory scratch;
    const auto dir = scratch.path() / ("xb_property_" + shape.name);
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
      CHECK(xml_test::difference(expected[i], actual[i]).empty());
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

  const std::string grouped = "<a>stop</a><c>start</c><g>stop</g><h>start</h>";
  CHECK(compile_and_run(
            files,
            round_trip_program("<t xmlns=\"urn:r\">" + grouped + "</t>",
                               "if (std::get<r::phase>(v.choice_4) != "
                               "r::phase::start) return 1;",
                               grouped),
            "enum_choice_group_run") == 0);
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
                  const binding_value_checks& value_checks = {},
                  bool compare_xml = false,
                  const std::string& writer = "writer") {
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
        const auto xml_check =
            compare_xml
                ? "  if(auto diff=xml_test::difference(R\"xml(" + document +
                      ")xml\",os.str()); !diff.empty()) { std::cerr << diff << "
                      "os.str(); return 200; }\n"
                : std::string{};
        // The block reads the document, writes the value (the writer
        // is empty), and reads the written text.
        body += " {\n  const " + binding.cpp_type +
                " value = [&] {\n"
                "   xb::expat_reader reader(R\"xml(" +
                document + ")xml\");\n   reader.read();\n   return " +
                binding.read_expression + ";\n  }();\n" + value_check +
                "  std::ostringstream os;\n  {\n"
                "   xb::ostream_writer " +
                writer + "(os);\n   " + binding.write_statements + "\n  }\n" +
                xml_check +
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
                         const binding_value_checks& value_checks = {},
                         bool compare_xml = false) {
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
        files, binding_program(bindings, documents, value_checks, compare_xml),
        label);
  }

  int
  run_binding_round_trip(const std::string& schema,
                         const binding_document_list& documents,
                         const std::string& header, const std::string& label,
                         std::size_t bindings_expected,
                         const binding_value_checks& value_checks = {},
                         bool compare_xml = false) {
    return run_binding_round_trip(std::vector<std::string>{schema}, documents,
                                  header, label, bindings_expected,
                                  value_checks, compare_xml);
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
TEST_CASE("the binding of a nillable global element of a simple type reads "
          "and writes the nil value and a value",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="n" type="xs:int" nillable="true"/>
</xs:schema>)";
  const std::string start =
      "<n xmlns:i='http://www.w3.org/2001/XMLSchema-instance' i:nil='";
  const binding_document_list documents = {{"n", start + "true'/>"},
                                           {"n", start + "1'/>"},
                                           {"n", start + "false'>3</n>"},
                                           {"n", start + "0'>4</n>"},
                                           {"n", "<n>5</n>"}};
  const binding_value_checks checks = {
      {documents[0].second, "value.index()==0"},
      {documents[1].second, "value.index()==0"},
      {documents[2].second, "std::get<1>(value)==3"},
      {documents[3].second, "std::get<1>(value)==4"},
      {documents[4].second, "std::get<1>(value)==5"}};
  CHECK(run_binding_round_trip(schema, documents, "generated.hpp",
                               "element_bindings_nillable_simple", 1, checks,
                               true) == 0);
}

TEST_CASE("the binding of a nillable global element of a complex type reads "
          "and writes the nil value and a value",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="R"><xs:sequence>
    <xs:element name="a" type="xs:string"/>
  </xs:sequence><xs:attribute name="id" type="xs:string"/></xs:complexType>
  <xs:element name="r" type="R" nillable="true"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"r", "<r xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
            " xsi:nil=\"true\" id=\"7\"/>"},
      {"r", "<r><a>t</a></r>"}};
  CHECK(run_binding_round_trip(
            schema, documents, "generated.hpp",
            "element_bindings_nillable_complex", 1,
            {{documents.front().second,
              "std::get<0>(value).attributes.at(0).value()==\"7\""}},
            true) == 0);
}

// Part 1 section 3.3.4.3 clause 5.1 and section 3.3.5.5: an element without
// content has the value of the value constraint.
TEST_CASE("the binding of a global element with a default value reads the "
          "default of an empty element",
          "[codegen][compile][run][binding]") {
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

TEST_CASE("the binding of a global element with a fixed value reads the "
          "fixed value of an empty element",
          "[codegen][compile][run][binding]") {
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
TEST_CASE("the bindings of an element with a restriction of a union read and "
          "write each member",
          "[codegen][compile][run][binding]") {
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

TEST_CASE("choice identity survives equal payloads and group references",
          "[codegen][compile][run]") {
  auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:group name="G"><xs:choice><xs:element name="h" type="xs:string"/>
  </xs:choice></xs:group>
  <xs:complexType name="T"><xs:sequence>
    <xs:choice><xs:element name="pickup" type="xs:string"/>
      <xs:element name="delivery" type="xs:string"/></xs:choice>
    <xs:choice maxOccurs="unbounded"><xs:group ref="G"/>
      <xs:element name="f" type="xs:string"/></xs:choice>
  </xs:sequence></xs:complexType>
</xs:schema>)");
  for (const auto& [name, index] :
       {std::pair{"pickup", 0}, std::pair{"delivery", 1}}) {
    const std::string elements = "<" + std::string(name) + ">desk</" + name +
                                 "><h>a</h><f>b</f><h>c</h>";
    CHECK(
        compile_and_run(files,
                        round_trip_program(
                            "<t xmlns=\"urn:r\">" + elements + "</t>",
                            "if (v.choice.index() != " + std::to_string(index) +
                                " || v.choice_2.size() != 3 || "
                                "v.choice_2[0].index() != 0 || "
                                "v.choice_2[1].index() != 1 || "
                                "v.choice_2[2].index() != 0) return 1;",
                            elements),
                        name) == 0);
  }
}

TEST_CASE("a repeated choice collects consecutive products in one branch",
          "[codegen][compile][run]") {
  auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:complexType name="T"><xs:choice maxOccurs="unbounded">
    <xs:element name="product" type="xs:int" maxOccurs="unbounded"/>
    <xs:element name="note" type="xs:string"/>
  </xs:choice></xs:complexType>
</xs:schema>)");
  const std::string elements =
      "<product>1</product><product>2</product><note>x</note>";
  CHECK(
      compile_and_run(files,
                      round_trip_program(
                          "<t xmlns=\"urn:r\">" + elements + "</t>",
                          "if(v.choice.size()!=2 || "
                          "std::get<0>(v.choice[0])!=std::vector<int32_t>{1,2}"
                          " || std::get<1>(v.choice[1])!=\"x\") return 1;",
                          elements),
                      "products") == 0);
}

TEST_CASE("list conversions apply to elements attributes and union members",
          "[codegen][compile][run]") {
  auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:simpleType name="Phase"><xs:restriction base="xs:string">
    <xs:enumeration value="start"/><xs:enumeration value="stop"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="Phases"><xs:list itemType="Phase"/></xs:simpleType>
  <xs:simpleType name="Numbers"><xs:list itemType="xs:int"/></xs:simpleType>
  <xs:simpleType name="Either"><xs:union memberTypes="Numbers Phase"/></xs:simpleType>
  <xs:complexType name="T"><xs:sequence>
    <xs:element name="n" type="Numbers"/>
    <xs:element name="u" type="Either"/>
  </xs:sequence><xs:attribute name="p" type="Phases"/></xs:complexType>
</xs:schema>)");
  CHECK(
      compile_and_run(
          files,
          round_trip_program(
              "<t xmlns=\"urn:r\" p=\"start  stop\"><n> 2\n3\t-4 </n><u>5 "
              "6</u></t>",
              R"(if(v.n!=r::numbers{2,3,-4} || std::get<0>(v.u)!=r::numbers{5,6} ||
         v.p!=r::phases{r::phase::start,r::phase::stop}) return 1;
       xb::expat_reader empty("<t xmlns='urn:r' p=''><n/><u/></t>");
       empty.read();
       auto e = r::read_t(empty);
       if(!e.p || !e.p->empty() || !e.n.empty() || !std::get<0>(e.u).empty()) return 2;
       xb::expat_reader bad("<t xmlns='urn:r'><n>1 nope</n><u/></t>");
       bad.read();
       try { (void)r::read_t(bad); return 3; } catch(const std::exception&) {})",
              "p=\"start stop\"><n>2 3 -4</n><u>5 6</u>"),
          "list_values") == 0);
}

TEST_CASE("read-only classes expose const access and round trip in each mode",
          "[codegen][compile][run]") {
  for (auto mode : {output_mode::header_only, output_mode::split,
                    output_mode::file_per_type}) {
    codegen_options options;
    options.encapsulation = encapsulation_mode::read_only;
    options.mode = mode;
    auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r"
           targetNamespace="urn:r" elementFormDefault="qualified">
<xs:complexType name="T"><xs:sequence>
<xs:element name="a" type="xs:int"/>
<xs:element name="b" type="xs:int" maxOccurs="unbounded"/>
</xs:sequence><xs:attribute name="id" type="xs:string"/></xs:complexType>
</xs:schema>)",
                                    options);
    CHECK(compile_and_run(
              files,
              round_trip_program(
                  "<t xmlns=\"urn:r\" id=\"x\"><a>3</a><b>1</b><b>2</b></t>",
                  R"([]<class T>(T& x){
        static_assert(!requires { x.set_a(1); });
        static_assert(!requires { x.clear_id(); });
        static_assert(!requires { x.b_push_back(1); });
        static_assert(!requires { x.b(0)=1; });
        static_assert(!requires { *x.b_begin()=1; });
      }(v);
      if(v.id()!="x" || v.a()!=3 || v.b_size()!=2 || v.b(1)!=2) return 1;)",
                  "id=\"x\"><a>3</a><b>1</b><b>2</b>"),
              "read_only") == 0);
  }
}

TEST_CASE("anyType preserves the complete global and nested element",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:element name="x" type="xs:anyType"/><xs:element name="y"/>
  <xs:complexType name="Box"><xs:sequence>
    <xs:element name="a"/><xs:element name="b" type="xs:anyType"/>
  </xs:sequence></xs:complexType>
  <xs:element name="box" type="Box"/>
</xs:schema>)";
  const binding_document_list documents = {
      {"x", "<x/>"},
      {"y", "<y xmlns:p='urn:p' p:id='7'>a<p:child xml:lang='en'/>b</y>"},
      {"box", "<box><a>first</a><b><c/></b></box>"}};
  CHECK(run_binding_round_trip(
            schema, documents, "generated.hpp", "any_bindings", 3,
            {{documents[1].second,
              "value.children().size()==3 && "
              "value.attributes().at(0).name()==xb::qname{\"urn:p\",\"id\"}"},
             {documents[2].second, "value.a.name().local_name()==\"a\" && "
                                   "value.b.children().size()==1"}},
            true) == 0);
}

TEST_CASE("bindings keep named and anonymous C++ name collisions distinct in "
          "either order",
          "[codegen][compile][run][binding]") {
  const std::string named = R"(<xs:complexType name="fooType"><xs:sequence>
    <xs:element name="p" type="xs:string"/></xs:sequence></xs:complexType>
    <xs:element name="bar" type="fooType"/>)";
  const std::string anonymous =
      R"(<xs:element name="foo"><xs:complexType><xs:sequence>
    <xs:element name="q" type="xs:string"/></xs:sequence></xs:complexType></xs:element>)";
  for (const auto& declarations : {named + anonymous, anonymous + named}) {
    const auto schema =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">)" +
        declarations + "</xs:schema>";
    const binding_document_list docs = {{"bar", "<bar><p>a</p></bar>"},
                                        {"foo", "<foo><q>b</q></foo>"}};
    CHECK(run_binding_round_trip(schema, docs, "generated.hpp", "collision", 2,
                                 {{docs[0].second, "value.p==\"a\""},
                                  {docs[1].second, "value.q==\"b\""}}) == 0);
  }
}

TEST_CASE("union restrictions test lexical patterns before conversion",
          "[codegen][compile][run]") {
  auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r" targetNamespace="urn:r">
  <xs:simpleType name="U"><xs:union memberTypes="xs:int xs:boolean"/></xs:simpleType>
  <xs:simpleType name="PU"><xs:restriction base="U"><xs:pattern value="01"/><xs:pattern value="true"/></xs:restriction></xs:simpleType>
</xs:schema>)");
  CHECK(compile_and_run(files, R"(
    if(std::get<0>(r::parse_pu(" 01 "))!=1 || !std::get<1>(r::parse_pu("true"))) return 1;
    try { (void)r::parse_pu("1"); return 2; } catch(const std::exception&) {}
    if(r::validate_pu(r::parse_pu("01")) || !r::validate_pu(r::parse_pu("true"))) return 3;
    return 0;)",
                        "pattern_union") == 0);
}

TEST_CASE("split code without a target namespace links a separate consumer",
          "[codegen][compile][run]") {
  codegen_options options;
  options.mode = output_mode::split;
  const auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:complexType name="T"><xs:sequence><xs:element name="x" type="xs:string"/></xs:sequence></xs:complexType>
</xs:schema>)",
                                        options);
  CHECK(compile_and_run(files, R"(
    xb::expat_reader reader("<t><x>abc</x></t>");
    reader.read();
    const auto value=read_t(reader);
    if(value.x!="abc") return 1;
    std::ostringstream os;
    xb::ostream_writer writer(os);
    writer.start_element({"","t"});
    write_t(value,writer);
    writer.end_element();
    return os.str()=="<t><x>abc</x></t>" ? 0 : 2;)",
                        "split_plain") == 0);
}

TEST_CASE("anySimpleType retains its lexical text",
          "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:element name="text" type="xs:anySimpleType"/></xs:schema>)";
  const std::string document = "<text>  arbitrary 01 </text>";
  CHECK(run_binding_round_trip(
            schema, {{"text", document}}, "generated.hpp", "any_simple", 1,
            {{document, "value == \"  arbitrary 01 \""}}) == 0);
}

TEST_CASE(
    "union aliases use the owning namespace and work in either document order",
    "[codegen][compile][run][binding]") {
  for (const std::string ns : {"urn:a", "urn:b"}) {
    const std::string first =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:a" xmlns="urn:a">
      <xs:simpleType name="Num"><xs:union memberTypes="xs:int xs:string"/></xs:simpleType>
      <xs:element name="n" type="Num"/></xs:schema>)";
    const std::string second =
        "<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema' "
        "targetNamespace='" +
        ns + "' xmlns='" + ns + "'>" +
        R"(<xs:simpleType name="Count"><xs:union memberTypes="xs:int xs:string"/></xs:simpleType>
      <xs:element name="c" type="Count"/></xs:schema>)";
    for (bool reverse : {false, true}) {
      schema_set schemas;
      for (const auto& text :
           {reverse ? second : first, reverse ? first : second}) {
        expat_reader reader(text);
        schemas.add(schema_parser{}.parse(reader));
      }
      schemas.resolve();
      auto types = type_map::defaults();
      codegen gen(schemas, types);
      const auto docs =
          binding_document_list{{"n", "<n xmlns='urn:a'>4</n>"},
                                {"c", "<c xmlns='" + ns + "'>word</c>"}};
      CHECK(compile_and_run(
                gen.generate(),
                binding_program(
                    gen.element_bindings("sink"), docs,
                    {{docs[0].second, "std::get<0>(value)==4"},
                     {docs[1].second, "std::get<1>(value)==\"word\""}},
                    true, "sink"),
                "union_alias") == 0);
    }
  }
}

TEST_CASE(
    "QName attributes and text round trip with default and shadowed namespaces",
    "[codegen][compile][run][binding]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:r" targetNamespace="urn:r" elementFormDefault="qualified">
  <xs:complexType name="T"><xs:sequence><xs:element name="q" type="xs:QName" maxOccurs="unbounded"/></xs:sequence>
    <xs:attribute name="ref" type="xs:QName"/></xs:complexType>
  <xs:element name="t" type="T"/>
  <xs:simpleType name="Key"><xs:restriction base="xs:QName"><xs:maxLength value="1"/></xs:restriction></xs:simpleType>
  <xs:element name="name" type="Key"/>
</xs:schema>)";
  const binding_document_list docs = {
      {"t", "<t xmlns='urn:r' xmlns:p='urn:a' xmlns:z='urn:a' "
            "ref='p:k'><q>z:k</q><q xmlns:p='urn:b'>p:k</q><q>k</q></t>"},
      {"t", "<r:t xmlns:r='urn:r' ref='k'><r:q>k</r:q></r:t>"},
      {"name", "<r:name xmlns:r='urn:r'>k</r:name>"}};
  CHECK(
      run_binding_round_trip(
          schema, docs, "r.hpp", "qnames", 2,
          {{docs[0].second,
            R"(value.ref==xb::qname{"urn:a","k"} && value.q==std::vector<xb::qname>{{"urn:a","k"},{"urn:b","k"},{"urn:r","k"}})"},
           {docs[1].second,
            R"(value.ref==xb::qname{"","k"} && value.q.at(0)==*value.ref)"},
           {docs[2].second, R"(value==xb::qname{"","k"})"}}) == 0);
}

TEST_CASE("generated validators enforce inherited integer bounds",
          "[codegen][compile][run][bounds]") {
  auto files = generate_from_text(
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:sensor" xmlns="urn:sensor">
<xs:simpleType name="Base"><xs:restriction base="xs:unsignedShort"><xs:minInclusive value="2"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Range"><xs:restriction base="Base"><xs:maxInclusive value="100"/></xs:restriction></xs:simpleType>
<xs:complexType name="Reading"><xs:sequence><xs:element name="id" type="xs:unsignedShort"/><xs:element name="qty" type="Range"/></xs:sequence></xs:complexType>
</xs:schema>
)");
  CHECK(compile_and_run(files, R"(
    return !sensor::validate_range(1) && sensor::validate_range(2) &&
           sensor::validate_range(100) && !sensor::validate_range(101) ? 0 : 1;
  )",
                        "inherited_bounds") == 0);
}

TEST_CASE("temporal facets use XSD partial ordering",
          "[codegen][compile][run][temporal]") {
  auto files = generate_from_text(
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:calendar">
  <xs:simpleType name="Start"><xs:restriction base="xs:dateTime"><xs:minInclusive value="2023-01-01T00:00:00Z"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Limit"><xs:restriction base="xs:duration"><xs:maxInclusive value="P1M"/></xs:restriction></xs:simpleType>
</xs:schema>
)");
  CHECK(compile_and_run(files, R"(
    if (!calendar::validate_start(xb::date_time("2022-12-31T19:00:00-05:00"))) return 1;
    if (calendar::validate_start(xb::date_time("2023-01-01T00:00:00"))) return 2;
    if (!calendar::validate_start(xb::date_time("2023-01-02T00:00:00"))) return 3;
    if (calendar::validate_limit(xb::duration("P30D"))) return 4;
    if (!calendar::validate_limit(xb::duration("P27D"))) return 5;
    return 0;
  )",
                        "temporal_bounds") == 0);
}

TEST_CASE("XML differences identify the first changed event independently of "
          "bindings",
          "[codegen][difference]") {
  using xml_test::difference;
  CHECK(difference("<a><b c=''/></a>", "<a><b/></a>") == "/a[1]/b[1]/@c");
  CHECK(difference("<a/>", "<a c=''/>") == "/a[1]/@c");
  CHECK(difference("<a><x/><y/></a>", "<a><y/><x/></a>") == "/a[1]/x[1]");
  const std::string start =
      "<a xmlns:i='http://www.w3.org/2001/XMLSchema-instance' ";
  CHECK(difference(start + "i:nil='1'/>", "<a/>") ==
        "/a[1]/@{http://www.w3.org/2001/XMLSchema-instance}nil");
  CHECK(difference(start + "xmlns:t='urn:a' i:type='t:x'/>",
                   start + "xmlns:u='urn:a' i:type='u:x'/>")
            .empty());
  CHECK_FALSE(difference(start + "xmlns:t='urn:a' i:type='t:x'/>",
                         start + "xmlns:t='urn:b' i:type='t:x'/>")
                  .empty());
}

TEST_CASE(
    "global recursive and substitution bindings preserve XML in both modes",
    "[codegen][binding][recursive]") {
  auto schemas = parse_text_schema(
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns="urn:forest" targetNamespace="urn:forest" elementFormDefault="qualified">
 <xs:complexType name="Node"><xs:sequence><xs:element name="child" type="Node" minOccurs="0" maxOccurs="unbounded"/></xs:sequence><xs:attribute name="label" type="xs:string"/></xs:complexType>
 <xs:element name="tree" type="Node"/>
 <xs:element name="head" type="xs:string"/>
 <xs:element name="member" type="xs:string" substitutionGroup="head"/>
 <xs:element name="abstractHead" type="xs:string" abstract="true"/>
 <xs:element name="concrete" type="xs:string" substitutionGroup="abstractHead"/>
</xs:schema>
)");
  const binding_document_list docs{
      {"tree", "<tree xmlns='urn:forest' label=''><child><child "
               "label='deep'/></child></tree>"},
      {"head", "<head xmlns='urn:forest'>one</head>"},
      {"member", "<member xmlns='urn:forest'>two</member>"},
      {"concrete", "<concrete xmlns='urn:forest'>three</concrete>"}};
  auto types = type_map::defaults();
  for (auto mode : {output_mode::header_only, output_mode::split}) {
    codegen_options options;
    options.mode = mode;
    codegen gen(schemas, types, options);
    auto bindings = gen.element_bindings();
    REQUIRE(bindings.size() == docs.size());
    for (const auto& binding : bindings)
      CHECK(binding.name.local_name() != "abstractHead");
    CHECK(compile_and_run(
              gen.generate(),
              binding_program(
                  bindings, docs,
                  {{docs[0].second,
                    "value.child.at(0)->child.at(0)->label==\"deep\""}},
                  true),
              "recursive_binding") == 0);
  }
}

TEST_CASE(
    "QName defaults use declaration bindings only on empty non-nil elements",
    "[codegen][binding][qdefault]") {
  const std::string schema =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:p="urn:declaration">
    <xs:element name="q" type="xs:QName" default="p:key" nillable="true"/>
  </xs:schema>)";
  const binding_document_list docs = {
      {"q", "<q xmlns:p='urn:instance'/>"},
      {"q", "<q xmlns:p='urn:instance'>p:key</q>"},
      {"q",
       "<q xmlns:i='http://www.w3.org/2001/XMLSchema-instance' i:nil='1'/>"}};
  CHECK(run_binding_round_trip(
            schema, docs, "generated.hpp", "qdefault", 1,
            {{docs[0].second,
              R"(std::get<1>(value)==xb::qname{"urn:declaration","key"})"},
             {docs[1].second,
              R"(std::get<1>(value)==xb::qname{"urn:instance","key"})"},
             {docs[2].second, "value.index()==0"}}) == 0);
}

namespace {
  using binding_signature = std::map<qname, std::vector<std::string>>;

  binding_signature
  signatures(const std::vector<element_binding>& bindings) {
    binding_signature names;
    for (const auto& b : bindings)
      names.emplace(b.name, std::vector<std::string>{b.header, b.cpp_type,
                                                     b.read_expression,
                                                     b.write_statements});
    return names;
  }

  bool
  generated_example_passes(const xml_test::example& sample, output_mode mode,
                           bool compile = true) {
    auto types = type_map::defaults();
    codegen_options opts;
    opts.mode = mode;
    const auto single = parse_text_schema(sample.schema());
    const auto expected =
        signatures(codegen(single, types, opts).element_bindings());
    if (expected.size() != 2 || !expected.contains({"urn:records", "record"}) ||
        !expected.contains({"urn:records", "copy"}))
      return false;
    for (bool reverse : {false, true}) {
      schema_set schemas;
      for (const auto& document : sample.parts(reverse)) {
        expat_reader reader(document);
        schemas.add(schema_parser().parse(reader));
      }
      schemas.resolve();
      codegen gen(schemas, types, opts);
      const auto files = gen.generate();
      const auto bindings = gen.element_bindings();
      if (bindings.size() != expected.size() ||
          signatures(bindings) != expected || files != gen.generate())
        return false;
      if (compile &&
          compile_and_run(
              files, binding_program(bindings, sample.documents(), {}, true),
              "schema_examples") != 0)
        return false;
    }
    return true;
  }
} // namespace

TEST_CASE("generated schemas and matching documents retain values and XML",
          "[codegen][compile][examples]") {
  const auto* replay = std::getenv("XB_PROPERTY_SEED");
  const unsigned seed = replay ? std::stoul(replay) : 20260101u;
  CAPTURE(seed);
  random_engine engine(seed);
  for (unsigned trial = 0; trial < 24; ++trial) {
    const unsigned width = 2 + 2 * (trial % 3);
    const auto original = xml_test::generate_example(engine, width);
    for (auto mode : {output_mode::header_only, output_mode::split}) {
      CAPTURE(mode, width, trial);
      const auto fails = [&](const auto& sample) {
        return !generated_example_passes(sample, mode, trial < 3);
      };
      if (fails(original)) {
        auto sample = original;
        for (std::size_t i = 0; i < original.attributes.size(); ++i) {
          auto reduced = original.only_row(i);
          if (fails(reduced)) {
            sample = std::move(reduced);
            break;
          }
        }
        for (auto i = sample.columns.size(); i > 0; --i) {
          auto reduced = sample.without_column(i - 1);
          if (fails(reduced)) sample = std::move(reduced);
        }
        std::string examples;
        for (const auto& doc : sample.documents())
          examples += doc.second + "\n";
        FAIL("XB_PROPERTY_SEED=" << seed << "\n"
                                 << sample.schema() << "\n"
                                 << examples);
      }
      SUCCEED();
    }
  }
}

TEST_CASE(
    "mixed content keeps text distinct from string children and wildcards",
    "[codegen][compile][mixed_slots]") {
  const auto schema = repeat_schema_head + R"(
    <xs:complexType name="T" mixed="true"><xs:choice minOccurs="0" maxOccurs="unbounded">
      <xs:element name="a" type="xs:string"/><xs:element name="b" type="xs:string"/>
      <xs:any namespace="##other" processContents="skip"/>
    </xs:choice></xs:complexType>
    <xs:element name="t" type="T"/></xs:schema>)";
  const binding_document_list docs = {
      {"t", "<t xmlns='urn:r'>a&amp;b<a>x</a><b>y</b><z "
            "xmlns='urn:z'>w</z>tail</t>"}};
  CHECK(run_binding_round_trip(
            schema, docs, "r.hpp", "mixed_slots", 1,
            {{docs[0].second,
              "value.content.size()==5 && value.content[1].index()==1 && "
              "value.content[2].index()==2 && value.content[3].index()==3"}},
            true) == 0);
}

TEST_CASE("one namespace allocates collision-free names across documents",
          "[codegen][compile][binding][documents]") {
  const std::string named =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:m" xmlns="urn:m"><xs:complexType name="fooType"><xs:attribute name="id" type="xs:string"/></xs:complexType><xs:element name="named" type="fooType"/></xs:schema>
)";
  const std::string anonymous =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:m" xmlns="urn:m"><xs:element name="foo"><xs:complexType><xs:attribute name="code" type="xs:int"/></xs:complexType></xs:element></xs:schema>
)";
  const binding_document_list docs = {
      {"named", "<named xmlns='urn:m' id='x'/>"},
      {"foo", "<foo xmlns='urn:m' code='7'/>"}};
  for (bool reverse : {false, true}) {
    const std::vector<std::string> input = {reverse ? anonymous : named,
                                            reverse ? named : anonymous};
    CHECK(run_binding_round_trip(input, docs, "m.hpp", "multi_collision", 2,
                                 {{docs[0].second, "value.id==\"x\""},
                                  {docs[1].second, "value.code==7"}},
                                 true) == 0);
  }
}

TEST_CASE("repeated refs with the same local name retain namespace identity",
          "[codegen][compile][binding][documents]") {
  const std::string root =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:a="urn:a" xmlns:b="urn:b">
    <xs:element name="root"><xs:complexType><xs:sequence>
      <xs:element ref="a:item" maxOccurs="unbounded"/>
      <xs:element ref="b:item" maxOccurs="unbounded"/>
    </xs:sequence></xs:complexType></xs:element></xs:schema>)";
  const auto item = [](std::string ns) {
    return "<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema' "
           "targetNamespace='" +
           ns +
           "'>"
           "<xs:element name='item'><xs:complexType><xs:attribute name='id' "
           "type='xs:string'/></xs:complexType></xs:element></xs:schema>";
  };
  schema_set schemas;
  for (const auto& text : {root, item("urn:a"), item("urn:b")}) {
    expat_reader reader(text);
    schemas.add(schema_parser{}.parse(reader));
  }
  schemas.resolve();
  auto types = type_map::defaults();
  codegen gen(schemas, types);
  const binding_document_list docs = {
      {"root", "<root xmlns:a='urn:a' xmlns:b='urn:b'><a:item "
               "id='one'/><b:item id='two'/></root>"}};
  CHECK(
      compile_and_run(
          gen.generate(),
          binding_program(
              gen.element_bindings(), docs,
              {{docs.front().second,
                R"(value.item.at(0).id=="one" && value.item_.at(0).id=="two")"}},
              true),
          "same_local_name") == 0);
}

TEST_CASE("mutually recursive mixed content stores recursive alternatives by "
          "value through pointers",
          "[codegen][compile][mixed_slots]") {
  const auto schema = repeat_schema_head + R"(
    <xs:complexType name="A" mixed="true"><xs:choice minOccurs="0" maxOccurs="unbounded">
      <xs:element name="b" type="B"/>
    </xs:choice></xs:complexType>
    <xs:complexType name="B" mixed="true"><xs:choice minOccurs="0" maxOccurs="unbounded">
      <xs:element name="a" type="A"/>
    </xs:choice></xs:complexType>
    <xs:element name="t" type="A"/></xs:schema>)";
  const binding_document_list docs = {
      {"t", "<t xmlns='urn:r'>before<b><a>inner</a></b>after</t>"}};
  CHECK(
      run_binding_round_trip(
          schema, docs, "r.hpp", "recursive_mixed", 1,
          {{docs[0].second,
            R"(std::get<0>(std::get<1>(std::get<1>(value.content.at(1))->content.at(0))->content.at(0))=="inner")"}},
          true) == 0);
}

TEST_CASE("an inline declaration never hides a later named type",
          "[codegen][compile][inline]") {
  const std::string named =
      R"(<xs:complexType name="a_type"><xs:attribute name="id" type="xs:string" use="required"/></xs:complexType><xs:element name="b" type="a_type"/>)";
  const std::string local =
      R"(<xs:element name="a"><xs:complexType><xs:attribute name="n" type="xs:int" use="required"/></xs:complexType></xs:element>)";
  const binding_document_list docs = {{"a", "<a n='4'/>"},
                                      {"b", "<b id='x'/>"}};
  for (bool reverse : {false, true}) {
    const auto schema =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">)" +
        (reverse ? named + local : local + named) + "</xs:schema>";
    CHECK(run_binding_round_trip(schema, docs, "generated.hpp", "inline_order",
                                 2,
                                 {{docs[0].second, "value.n==4"},
                                  {docs[1].second, "value.id==\"x\""}},
                                 true) == 0);
  }
}

TEST_CASE("union members with the same storage honor distinct restrictions",
          "[codegen][compile][member_bounds]") {
  const std::string schema =
      R"x(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:a" xmlns="urn:a">
  <xs:simpleType name="Small"><xs:restriction base="xs:int"><xs:totalDigits value="2"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Big"><xs:restriction base="xs:int"><xs:minInclusive value="100"/></xs:restriction></xs:simpleType>
  <xs:simpleType name="Left"><xs:union memberTypes="Small xs:string"/></xs:simpleType>
  <xs:simpleType name="Right"><xs:union memberTypes="Big xs:string"/></xs:simpleType>
  <xs:element name="l" type="Left"/><xs:element name="r" type="Right"/>
</xs:schema>
)x";
  const binding_document_list docs = {{"l", "<l xmlns='urn:a'>99</l>"},
                                      {"l", "<l xmlns='urn:a'>100</l>"},
                                      {"r", "<r xmlns='urn:a'>99</r>"},
                                      {"r", "<r xmlns='urn:a'>100</r>"}};
  CHECK(run_binding_round_trip(
            schema, docs, "a.hpp", "member_bounds", 2,
            {{docs[0].second, "value.index()==0 && a::validate_small(-99) && "
                              "!a::validate_small(-100)"},
             {docs[1].second, "value.index()==1"},
             {docs[2].second, "value.index()==1"},
             {docs[3].second, "value.index()==0"}},
            true) == 0);
}

TEST_CASE("an inherited child does not consume following siblings",
          "[codegen][compile][extension_siblings]") {
  const std::string schema =
      R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
    <xs:complexType name="Base"><xs:sequence><xs:element name="note" type="xs:string"/></xs:sequence></xs:complexType>
    <xs:complexType name="Extended"><xs:complexContent><xs:extension base="Base"><xs:sequence>
      <xs:element name="amount" type="xs:int" minOccurs="0"/>
    </xs:sequence></xs:extension></xs:complexContent></xs:complexType>
    <xs:element name="root"><xs:complexType><xs:sequence>
      <xs:element name="item" type="Extended" maxOccurs="unbounded"/>
    </xs:sequence></xs:complexType></xs:element></xs:schema>)";
  const binding_document_list docs = {
      {"root", "<root><item><note>x</note></item><item><note>y</"
               "note><amount>4</amount></item></root>"}};
  CHECK(run_binding_round_trip(
            schema, docs, "generated.hpp", "extension_siblings", 1,
            {{docs.front().second,
              "value.item.size()==2 && value.item[0].note==\"x\" && "
              "value.item[1].amount==4"}},
            true) == 0);
}

TEST_CASE("generated XML validation combines inherited bounds and enumeration",
          "[codegen][compile][member_bounds]") {
  const auto files = generate_from_text(
      R"xml(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:sensor" xmlns="urn:sensor">
<xs:simpleType name="Code"><xs:restriction base="xs:string"><xs:minLength value="2"/><xs:maxLength value="3"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Side"><xs:restriction base="Code"><xs:enumeration value="AB"/><xs:enumeration value="XYZ"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Small"><xs:restriction base="xs:short"><xs:totalDigits value="2"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Count"><xs:restriction base="Small"><xs:enumeration value="-2"/><xs:enumeration value="90"/></xs:restriction></xs:simpleType>
<xs:complexType name="Sample"><xs:sequence><xs:element name="code" type="Code"/><xs:element name="side" type="Side"/><xs:element name="count" type="Count"/><xs:element name="small" type="Small"/></xs:sequence></xs:complexType>
</xs:schema>
)xml");
  REQUIRE(compile_and_run(files, R"cpp(
    if (!sensor::validate_side("XYZ") || sensor::validate_side("XY")) return 1;
    if (!sensor::validate_count(-2) || sensor::validate_count(-3)) return 2;
    return 0;
  )cpp",
                          "inherited_enum") == 0);
}

TEST_CASE("QName lists and unions resolve value constraints in the declaration",
          "[codegen][binding][qdefault]") {
  const std::string schema = R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:p="urn:schema">
  <xs:simpleType name="Names"><xs:list itemType="xs:QName"/></xs:simpleType>
  <xs:simpleType name="Key"><xs:union memberTypes="xs:int xs:QName"/></xs:simpleType>
  <xs:element name="names" type="Names" default="p:first second"/>
  <xs:element name="key" type="Key" fixed="p:third"/>
</xs:schema>)";
  const binding_document_list docs{
      {"names", "<names xmlns:p='urn:instance'/>"},
      {"names", "<names xmlns:p='urn:instance'>p:first second</names>"},
      {"key", "<key xmlns:p='urn:instance'/>"},
      {"key", "<key xmlns:q='urn:schema'>q:third</key>"}};
  CHECK(
      run_binding_round_trip(
          schema, docs, "generated.hpp", "composite_qdefault", 2,
          {{docs[0].second,
            R"(value.at(0)==xb::qname{"urn:schema","first"} && value.at(1)==xb::qname{"","second"})"},
           {docs[1].second,
            R"(value.at(0)==xb::qname{"urn:instance","first"})"},
           {docs[2].second,
            R"(std::get<1>(value)==xb::qname{"urn:schema","third"})"},
           {docs[3].second,
            R"(std::get<1>(value)==xb::qname{"urn:schema","third"})"}}) == 0);
}

TEST_CASE("QName length has no value-space effect and list patterns use item "
          "formatters",
          "[codegen][compile][facet_format]") {
  const auto files = generate_from_text(R"(
<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
  <xs:simpleType name="Key"><xs:restriction base="xs:QName">
    <xs:maxLength value="1"/>
  </xs:restriction></xs:simpleType>
  <xs:simpleType name="Numbers"><xs:list itemType="xs:int"/></xs:simpleType>
  <xs:simpleType name="Pair"><xs:restriction base="Numbers">
    <xs:pattern value="[0-9]+ [0-9]+"/>
  </xs:restriction></xs:simpleType>
</xs:schema>)");
  CHECK(compile_and_run(files, R"(
    return validate_key(xb::qname{"urn:prefix","long"}) &&
           validate_pair({1, 2}) && !validate_pair({3}) ? 0 : 1;
  )",
                        "facet_format") == 0);
}
