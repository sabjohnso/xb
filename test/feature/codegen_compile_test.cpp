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

#include <cstdlib>
#include <filesystem>
#include <fstream>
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
  // `main_body`, runs the program, and gives its exit status (or -1 when
  // the compiler fails).
  int
  compile_and_run(const std::vector<cpp_file>& files,
                  const std::string& main_body, const std::string& test_name,
                  const std::string& extra_link_flags = "") {
    auto tmp_dir = fs::temp_directory_path() / ("xb_run_" + test_name);
    fs::create_directories(tmp_dir);
    cpp_writer writer;
    for (const auto& file : files) {
      std::ofstream out(tmp_dir / file.filename);
      out << writer.write(file);
    }
    {
      std::ofstream out(tmp_dir / "main.cpp");
      for (const auto& file : files) {
        if (file.kind == file_kind::header)
          out << "#include \"" << file.filename << "\"\n";
      }
      out << "#include <xb/expat_reader.hpp>\n"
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
    int status = -1;
    if (std::system(compile.c_str()) == 0) {
      const int raw = std::system(exe.c_str());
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

// Known gap: the generated reader and writer do not handle a repeated
// sequence or all group (the fields are vectors, and the reader assigns one
// value).  A nested repeated sequence has the same gap, so it is not new.
TEST_CASE("generate from a repeated top sequence or all compiles",
          "[codegen][compile][occurrence][!shouldfail]") {
  CHECK(top_compositor_compiles("repeat_sequence", compositor_kind::sequence,
                                content_kind::element_only, false, true));
  CHECK(top_compositor_compiles("repeat_all_wildcard", compositor_kind::all,
                                content_kind::element_only, true, true));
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

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
