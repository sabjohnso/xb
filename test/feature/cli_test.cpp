#include "../suite_common/testing/scratch_directory.hpp"

#include <catch2/catch_test_macros.hpp>

#define STRINGIFY_HELPER(x) #x
#define STRINGIFY(x) STRINGIFY_HELPER(x)

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static const std::string xb_cli = STRINGIFY(XB_CLI);
static const std::string schema_dir = STRINGIFY(XB_SCHEMA_DIR);
static const std::string probe_compiler = "\"" XB_CXX_COMPILER
                                          "\" -std=c++20 -I\"" +
                                          schema_dir + "/../src/include\" ";

// Portable exit code extraction: WEXITSTATUS on POSIX, raw value on Windows
static int
exit_code(int status) {
#ifdef _WIN32
  return status;
#else
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return -1;
#endif
}

static int
run_cli(const std::string& args) {
  std::string cmd = xb_cli + " " + args + " 2>/dev/null";
  return exit_code(std::system(cmd.c_str()));
}

static const fs::path&
cli_test_root() {
  static const xb::suite::testing::scratch_directory scratch;
  return scratch.path();
}

static std::string
make_tmp_dir(const std::string& name) {
  auto dir = cli_test_root() / ("xb_cli_" + name);
  fs::create_directories(dir);
  return dir.string();
}

static void
cleanup_dir(const std::string& path) {
  fs::remove_all(path);
}

static int
run_cli_stdout(const std::string& args, std::string& stdout_output) {
  auto tmp = cli_test_root() / "xb_cli_stdout.txt";
  std::string cmd = xb_cli + " " + args + " >" + tmp.string() + " 2>/dev/null";
  int rc = exit_code(std::system(cmd.c_str()));
  std::ifstream in(tmp);
  stdout_output.assign(std::istreambuf_iterator<char>(in),
                       std::istreambuf_iterator<char>());
  fs::remove(tmp);
  return rc;
}

TEST_CASE("--help exits 0 and produces output", "[cli]") {
  std::string out;
  int rc = run_cli_stdout("--help", out);
  CHECK(rc == 0);
  CHECK(out.find("xb") != std::string::npos);
}

TEST_CASE("-h exits 0 and produces output", "[cli]") {
  CHECK(run_cli("-h") == 0);
}

TEST_CASE("--version exits 0 and contains version", "[cli]") {
  std::string out;
  int rc = run_cli_stdout("--version", out);
  CHECK(rc == 0);
  CHECK(out.find("xb") != std::string::npos);
}

TEST_CASE("no subcommand exits 1 (usage error)", "[cli]") {
  CHECK(run_cli("") == 1);
}

TEST_CASE("generate --help exits 0", "[cli][generate]") {
  std::string out;
  int rc = run_cli_stdout("generate --help", out);
  CHECK(rc == 0);
  CHECK(out.find("output-dir") != std::string::npos);
}

TEST_CASE("generate with no arguments exits 1 (usage error)",
          "[cli][generate]") {
  CHECK(run_cli("generate") == 1);
}

TEST_CASE("nonexistent schema file exits 2 (file error)", "[cli][generate]") {
  CHECK(run_cli("generate nonexistent.xsd") == 2);
}

TEST_CASE("nonexistent type map file exits 2", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("tmapnotfound");
  int rc = run_cli("generate -t nonexistent.xml -o " + out_dir + " " +
                   schema_dir + "/xb-typemap.xsd");
  cleanup_dir(out_dir);
  CHECK(rc == 2);
}

TEST_CASE("generate from xb-typemap.xsd produces output file",
          "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_typemap");
  cleanup_dir(out_dir); // start fresh

  int rc =
      run_cli("generate -o " + out_dir + " " + schema_dir + "/xb-typemap.xsd");
  CHECK(rc == 0);

  // At least one file should exist in the output directory
  bool found_file = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      if (entry.is_regular_file()) {
        found_file = true;
        // File should be non-empty
        CHECK(fs::file_size(entry.path()) > 0);
      }
    }
  }
  CHECK(found_file);

  cleanup_dir(out_dir);
}

TEST_CASE("generated output contains expected content", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_content");
  cleanup_dir(out_dir);

  int rc =
      run_cli("generate -o " + out_dir + " " + schema_dir + "/xb-typemap.xsd");
  REQUIRE(rc == 0);

  // Read the first generated file and check it has C++ content
  bool found_pragma = false;
  for (const auto& entry : fs::directory_iterator(out_dir)) {
    if (entry.is_regular_file()) {
      std::ifstream in(entry.path());
      std::string content{std::istreambuf_iterator<char>(in),
                          std::istreambuf_iterator<char>()};
      if (content.find("#pragma once") != std::string::npos)
        found_pragma = true;
    }
  }
  CHECK(found_pragma);

  cleanup_dir(out_dir);
}

TEST_CASE("namespace mapping overrides generated namespace",
          "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_nsmap");
  cleanup_dir(out_dir);

  int rc = run_cli("generate -n \"http://xb.dev/typemap=custom_ns\" -o " +
                   out_dir + " " + schema_dir + "/xb-typemap.xsd");
  REQUIRE(rc == 0);

  // Read generated file and verify the custom namespace appears
  bool found_ns = false;
  for (const auto& entry : fs::directory_iterator(out_dir)) {
    if (entry.is_regular_file()) {
      std::ifstream in(entry.path());
      std::string content{std::istreambuf_iterator<char>(in),
                          std::istreambuf_iterator<char>()};
      if (content.find("custom_ns") != std::string::npos) found_ns = true;
    }
  }
  CHECK(found_ns);

  cleanup_dir(out_dir);
}

// ===== Output mode flags =====

TEST_CASE("default mode produces hpp and cpp files", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_default_mode");
  cleanup_dir(out_dir);

  int rc =
      run_cli("generate -o " + out_dir + " " + schema_dir + "/xb-typemap.xsd");
  CHECK(rc == 0);

  bool found_hpp = false;
  bool found_cpp = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      auto ext = entry.path().extension().string();
      if (ext == ".hpp") found_hpp = true;
      if (ext == ".cpp") found_cpp = true;
    }
  }
  CHECK(found_hpp);
  CHECK(found_cpp);

  cleanup_dir(out_dir);
}

TEST_CASE("--header-only produces only hpp files", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_header_only");
  cleanup_dir(out_dir);

  int rc = run_cli("generate --header-only -o " + out_dir + " " + schema_dir +
                   "/xb-typemap.xsd");
  CHECK(rc == 0);

  bool found_hpp = false;
  bool found_cpp = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      auto ext = entry.path().extension().string();
      if (ext == ".hpp") found_hpp = true;
      if (ext == ".cpp") found_cpp = true;
    }
  }
  CHECK(found_hpp);
  CHECK_FALSE(found_cpp);

  cleanup_dir(out_dir);
}

TEST_CASE("--file-per-type produces multiple hpp files", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_file_per_type");
  cleanup_dir(out_dir);

  int rc = run_cli("generate --file-per-type -o " + out_dir + " " + schema_dir +
                   "/xb-typemap.xsd");
  CHECK(rc == 0);

  int hpp_count = 0;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      if (entry.path().extension() == ".hpp") ++hpp_count;
    }
  }
  // Should have more than 1 header (per-type + umbrella)
  CHECK(hpp_count > 1);

  cleanup_dir(out_dir);
}

TEST_CASE("--header-only --file-per-type uses last flag", "[cli][generate]") {
  std::string out_dir = make_tmp_dir("gen_last_wins");
  cleanup_dir(out_dir);

  // json-commander flag_group: last flag wins
  int rc = run_cli("generate --header-only --file-per-type -o " + out_dir +
                   " " + schema_dir + "/xb-typemap.xsd");
  CHECK(rc == 0);

  // --file-per-type was last, so expect multiple hpp files
  int hpp_count = 0;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      if (entry.path().extension() == ".hpp") ++hpp_count;
    }
  }
  CHECK(hpp_count > 1);

  cleanup_dir(out_dir);
}

TEST_CASE("--list-outputs prints filenames without generating",
          "[cli][generate]") {
  std::string stdout_out;
  int rc = run_cli_stdout(
      "generate --list-outputs " + schema_dir + "/xb-typemap.xsd", stdout_out);
  CHECK(rc == 0);
  CHECK(!stdout_out.empty());
  // Should contain at least one filename
  CHECK(stdout_out.find(".hpp") != std::string::npos);
  CHECK(stdout_out.find(".cpp") != std::string::npos);
}

TEST_CASE("output to non-existent directory creates it", "[cli][generate]") {
  auto base = cli_test_root() / "xb_cli_mkdir_test";
  auto nested = base / "sub" / "dir";
  fs::remove_all(base);

  int rc = run_cli("generate -o " + nested.string() + " " + schema_dir +
                   "/xb-typemap.xsd");
  CHECK(rc == 0);
  CHECK(fs::exists(nested));

  fs::remove_all(base);
}

// ===== fetch subcommand =====

static std::string
read_file_contents(const fs::path& path) {
  std::ifstream in(path);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

TEST_CASE("fetch --help exits 0", "[cli][fetch]") {
  std::string out;
  int rc = run_cli_stdout("fetch --help", out);
  CHECK(rc == 0);
  CHECK(out.find("output-dir") != std::string::npos);
}

TEST_CASE("fetch with no arguments exits 1", "[cli][fetch]") {
  CHECK(run_cli("fetch") == 1);
}

TEST_CASE("fetch with nonexistent file exits 2", "[cli][fetch]") {
  CHECK(run_cli("fetch nonexistent.xsd") == 2);
}

TEST_CASE("fetch writes schema files to output directory", "[cli][fetch]") {
  std::string out_dir = make_tmp_dir("fetch_output");
  cleanup_dir(out_dir);

  int rc = run_cli("fetch " + schema_dir + "/xb-typemap.xsd --output-dir " +
                   out_dir);
  CHECK(rc == 0);

  bool found_xsd = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      if (entry.path().extension() == ".xsd") {
        found_xsd = true;
        CHECK(fs::file_size(entry.path()) > 0);
      }
    }
  }
  CHECK(found_xsd);

  cleanup_dir(out_dir);
}

TEST_CASE("fetch writes manifest with correct structure", "[cli][fetch]") {
  std::string out_dir = make_tmp_dir("fetch_manifest");
  cleanup_dir(out_dir);

  auto manifest = out_dir + "/manifest.json";
  int rc = run_cli("fetch " + schema_dir + "/xb-typemap.xsd --output-dir " +
                   out_dir + " --manifest " + manifest);
  REQUIRE(rc == 0);
  REQUIRE(fs::exists(manifest));

  auto content = read_file_contents(manifest);
  CHECK(content.find("\"root\"") != std::string::npos);
  CHECK(content.find("\"schemas\"") != std::string::npos);
  CHECK(content.find("\"path\"") != std::string::npos);
  CHECK(content.find("xb-typemap.xsd") != std::string::npos);

  cleanup_dir(out_dir);
}

TEST_CASE("fetch is idempotent", "[cli][fetch]") {
  std::string out_dir = make_tmp_dir("fetch_idempotent");
  cleanup_dir(out_dir);

  auto manifest = out_dir + "/manifest.json";
  std::string args = "fetch " + schema_dir + "/xb-typemap.xsd --output-dir " +
                     out_dir + " --manifest " + manifest;

  REQUIRE(run_cli(args) == 0);
  auto first_content = read_file_contents(manifest);

  // Second fetch should also succeed
  CHECK(run_cli(args) == 0);
  auto second_content = read_file_contents(manifest);

  // Manifest content should have the same structure
  CHECK(second_content.find("\"root\"") != std::string::npos);
  CHECK(second_content.find("xb-typemap.xsd") != std::string::npos);

  cleanup_dir(out_dir);
}

// ===== RELAX NG support =====

TEST_CASE("generate from .rnc produces output files", "[cli][generate][rng]") {
  std::string out_dir = make_tmp_dir("gen_rnc");
  cleanup_dir(out_dir);

  int rc = run_cli("generate -o " + out_dir + " " + schema_dir +
                   "/test-addressbook.rnc");
  CHECK(rc == 0);

  bool found_hpp = false;
  bool found_cpp = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      auto ext = entry.path().extension().string();
      if (ext == ".hpp") found_hpp = true;
      if (ext == ".cpp") found_cpp = true;
    }
  }
  CHECK(found_hpp);
  CHECK(found_cpp);

  cleanup_dir(out_dir);
}

TEST_CASE("generate from .rnc produces valid C++ content",
          "[cli][generate][rng]") {
  std::string out_dir = make_tmp_dir("gen_rnc_content");
  cleanup_dir(out_dir);

  int rc = run_cli("generate -o " + out_dir + " " + schema_dir +
                   "/test-addressbook.rnc");
  REQUIRE(rc == 0);

  bool found_pragma = false;
  bool found_struct = false;
  for (const auto& entry : fs::directory_iterator(out_dir)) {
    if (entry.is_regular_file()) {
      auto content = read_file_contents(entry.path());
      if (content.find("#pragma once") != std::string::npos)
        found_pragma = true;
      if (content.find("struct") != std::string::npos) found_struct = true;
    }
  }
  CHECK(found_pragma);
  CHECK(found_struct);

  cleanup_dir(out_dir);
}

TEST_CASE("generate from .rng produces output files", "[cli][generate][rng]") {
  std::string out_dir = make_tmp_dir("gen_rng");
  cleanup_dir(out_dir);

  int rc = run_cli("generate -o " + out_dir + " " + schema_dir +
                   "/test-addressbook.rng");
  CHECK(rc == 0);

  bool found_hpp = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      if (entry.path().extension() == ".hpp") found_hpp = true;
    }
  }
  CHECK(found_hpp);

  cleanup_dir(out_dir);
}

TEST_CASE("generate --list-outputs works with .rnc", "[cli][generate][rng]") {
  std::string out;
  int rc = run_cli_stdout(
      "generate --list-outputs " + schema_dir + "/test-addressbook.rnc", out);
  CHECK(rc == 0);
  CHECK(!out.empty());
  CHECK(out.find(".hpp") != std::string::npos);
}

// ---------------------------------------------------------------------------
// validate
// ---------------------------------------------------------------------------

namespace {

  const char* const list_xsd =
      "<?xml version=\"1.0\"?>\n"
      "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">\n"
      "  <xs:element name=\"list\">\n"
      "    <xs:complexType>\n"
      "      <xs:sequence>\n"
      "        <xs:element name=\"n\" type=\"xs:int\""
      " maxOccurs=\"unbounded\"/>\n"
      "      </xs:sequence>\n"
      "    </xs:complexType>\n"
      "  </xs:element>\n"
      "</xs:schema>\n";

  const char* const list_rnc =
      "datatypes xsd = \"http://www.w3.org/2001/XMLSchema-datatypes\"\n"
      "start = element list { element n { xsd:int }+ }\n";

  const char* const good_xml = "<list>\n<n>1</n>\n<n>2</n>\n</list>\n";
  const char* const bad_xml = "<list>\n<n>1</n>\n<n>x</n>\n<n>y</n>\n</list>\n";

  std::string
  write_file(const std::string& dir, const std::string& name,
             const std::string& content) {
    auto path = (fs::path(dir) / name).string();
    std::ofstream(path) << content;
    return path;
  }

  // Runs the CLI and gives the exit status and the text of stderr.
  int
  run_cli_stderr(const std::string& args, std::string& stderr_output) {
    auto tmp = cli_test_root() / "xb_cli_stderr.txt";
    std::string cmd = xb_cli + " " + args + " >/dev/null 2>" + tmp.string();
    int rc = exit_code(std::system(cmd.c_str()));
    std::ifstream in(tmp);
    stderr_output.assign(std::istreambuf_iterator<char>(in),
                         std::istreambuf_iterator<char>());
    fs::remove(tmp);
    return rc;
  }

  std::vector<std::string>
  lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);)
      lines.push_back(line);
    return lines;
  }

} // namespace

TEST_CASE("validate --help exits 0", "[cli][validate]") {
  std::string out;
  CHECK(run_cli_stdout("validate --help", out) == 0);
  CHECK(out.find("max-errors") != std::string::npos);
  CHECK(out.find("pattern-engine") != std::string::npos);
}

TEST_CASE("validate: a valid document exits 0 without output",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_ok");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", good_xml);
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + doc, err) == 0);
  CHECK(err.empty());
  cleanup_dir(dir);
}

TEST_CASE("validate: an invalid document exits 5, one line per error",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_bad");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", bad_xml);
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + doc, err) == 5);
  auto lines = lines_of(err);
  REQUIRE(lines.size() == 2);
  // The column of the line is 1-based.
  CHECK(lines[0].rfind(doc + ":3:5: /list/n[2]: ", 0) == 0);
  CHECK(lines[1].rfind(doc + ":4:5: /list/n[3]: ", 0) == 0);
  cleanup_dir(dir);
}

TEST_CASE("validate: several documents with mixed results", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_mixed");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + good + " " + bad +
                           " " + good,
                       err) == 5);
  auto lines = lines_of(err);
  REQUIRE(lines.size() == 2);
  for (const auto& line : lines)
    CHECK(line.rfind(bad + ":", 0) == 0);
  cleanup_dir(dir);
}

TEST_CASE("validate: a schema that does not parse exits 3", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_badschema");
  auto xsd = write_file(dir, "s.xsd", "<xs:schema");
  auto doc = write_file(dir, "d.xml", good_xml);
  CHECK(run_cli("validate --schema " + xsd + " " + doc) == 3);
  cleanup_dir(dir);
}

TEST_CASE("validate: a schema that does not compile exits 3",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_nocompile");
  auto xsd =
      write_file(dir, "s.xsd",
                 "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
                 "<xs:element name=\"b\" type=\"missing\"/></xs:schema>");
  auto doc = write_file(dir, "d.xml", "<b>1</b>");
  CHECK(run_cli("validate --schema " + xsd + " " + doc) == 3);
  cleanup_dir(dir);
}

TEST_CASE("validate: a schema that includes a file needs only the root",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_include");
  auto xsd =
      write_file(dir, "s.xsd",
                 "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
                 "<xs:include schemaLocation=\"parts/p.xsd\"/>"
                 "<xs:element name=\"list\" type=\"listType\"/></xs:schema>");
  fs::create_directories(fs::path(dir) / "parts");
  write_file(dir, "parts/p.xsd",
             "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
             "<xs:complexType name=\"listType\"><xs:sequence>"
             "<xs:element name=\"n\" type=\"xs:int\" maxOccurs=\"unbounded\"/>"
             "</xs:sequence></xs:complexType></xs:schema>");
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  CHECK(run_cli("validate --schema " + xsd + " " + good) == 0);
  CHECK(run_cli("validate --schema " + xsd + " " + bad) == 5);
  cleanup_dir(dir);
}

TEST_CASE("validate: a schema that imports a file needs only the root",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_import");
  auto xsd =
      write_file(dir, "s.xsd",
                 "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\""
                 " xmlns:p=\"urn:parts\">"
                 "<xs:import namespace=\"urn:parts\" schemaLocation=\"p.xsd\"/>"
                 "<xs:element name=\"list\" type=\"p:listType\"/></xs:schema>");
  write_file(dir, "p.xsd",
             "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\""
             " targetNamespace=\"urn:parts\">"
             "<xs:complexType name=\"listType\"><xs:sequence>"
             "<xs:element name=\"n\" type=\"xs:int\" maxOccurs=\"unbounded\""
             " form=\"unqualified\"/>"
             "</xs:sequence></xs:complexType></xs:schema>");
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  CHECK(run_cli("validate --schema " + xsd + " " + good) == 0);
  CHECK(run_cli("validate --schema " + xsd + " " + bad) == 5);
  cleanup_dir(dir);
}

TEST_CASE("validate: a root and an included file on the command line",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_include_twice");
  auto xsd =
      write_file(dir, "s.xsd",
                 "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
                 "<xs:include schemaLocation=\"p.xsd\"/>"
                 "<xs:element name=\"list\" type=\"listType\"/></xs:schema>");
  auto part = write_file(
      dir, "p.xsd",
      "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
      "<xs:complexType name=\"listType\"><xs:sequence>"
      "<xs:element name=\"n\" type=\"xs:int\" maxOccurs=\"unbounded\"/>"
      "</xs:sequence></xs:complexType></xs:schema>");
  auto good = write_file(dir, "good.xml", good_xml);
  CHECK(run_cli("validate --schema " + xsd + " --schema " + part + " " +
                good) == 0);
  cleanup_dir(dir);
}

TEST_CASE("validate: a document that is not well-formed exits 3",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_malformed");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", "<list><n>1</list>");
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + doc, err) == 3);
  CHECK(err.rfind(doc + ": ", 0) == 0);
  cleanup_dir(dir);
}

TEST_CASE("validate: a document that cannot be read exits 2",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_noread");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  CHECK(run_cli("validate --schema " + xsd + " " + dir + "/none.xml") == 2);
  cleanup_dir(dir);
}

TEST_CASE("validate --max-errors stops after n errors", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_max");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", bad_xml);
  std::string err;
  CHECK(run_cli_stderr("validate --max-errors 1 --schema " + xsd + " " + doc,
                       err) == 5);
  CHECK(lines_of(err).size() == 1);
  CHECK(run_cli("validate --max-errors 0 --schema " + xsd + " " + doc) == 1);
  cleanup_dir(dir);
}

TEST_CASE(
    "validate: the default limit is 100 errors, --no-error-limit removes it",
    "[cli][validate]") {
  auto dir = make_tmp_dir("validate_default_limit");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  std::string many = "<list>\n";
  for (int i = 0; i < 150; ++i)
    many += "<n>x</n>\n";
  many += "</list>\n";
  auto doc = write_file(dir, "d.xml", many);
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + doc, err) == 5);
  CHECK(lines_of(err).size() == 100);
  CHECK(run_cli_stderr("validate --no-error-limit --schema " + xsd + " " + doc,
                       err) == 5);
  CHECK(lines_of(err).size() == 150);
  CHECK(run_cli_stderr("validate --max-errors 150 --schema " + xsd + " " + doc,
                       err) == 5);
  CHECK(lines_of(err).size() == 150);
  cleanup_dir(dir);
}

TEST_CASE("validate --help names the default limit and the way to remove it",
          "[cli][validate]") {
  std::string out;
  CHECK(run_cli_stdout("validate --help", out) == 0);
  CHECK(out.find("default: 100") != std::string::npos);
  CHECK(out.find("no-error-limit") != std::string::npos);
}

TEST_CASE("validate: an RNC schema", "[cli][validate][rng]") {
  auto dir = make_tmp_dir("validate_rnc");
  auto rnc = write_file(dir, "s.rnc", list_rnc);
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  CHECK(run_cli("validate --schema " + rnc + " " + good) == 0);
  CHECK(run_cli("validate --schema " + rnc + " " + bad) == 5);
  cleanup_dir(dir);
}

TEST_CASE("validate: a schema file that cannot be read exits 2",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_noschema");
  auto doc = write_file(dir, "d.xml", good_xml);
  const auto missing = dir + "/none.xsd";
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + missing + " " + doc, err) == 2);
  CHECK(err == "xb validate: cannot open schema file: " + missing + "\n");
  cleanup_dir(dir);
}

// Review finding 4 (issue 15): a schema with an XSD 1.1 built-in type
// resolves, and the validator checks the type.  xs:dateTimeStamp needs a
// time zone.
TEST_CASE("validate: a schema with an XSD 1.1 built-in type",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_xsd11_type");
  auto xsd =
      write_file(dir, "s.xsd",
                 "<xs:schema "
                 "xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">\n"
                 "  <xs:element name=\"stamp\" type=\"xs:dateTimeStamp\"/>\n"
                 "</xs:schema>\n");
  auto good =
      write_file(dir, "good.xml", "<stamp>2026-11-28T10:00:00Z</stamp>\n");
  auto bad = write_file(dir, "bad.xml", "<stamp>2026-11-28T10:00:00</stamp>\n");
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + good, err) == 0);
  CHECK(err.empty());
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + bad, err) == 5);
  // The value error has the position of the end tag.
  CHECK(err == bad + ":1:27: /stamp: Invalid value: The text is not a valid "
                     "date or time of this type.\n");
  cleanup_dir(dir);
}

TEST_CASE("validate: the first failing document sets the status",
          "[cli][validate]") {
  auto dir = make_tmp_dir("validate_order");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  auto malformed = write_file(dir, "m.xml", "<list><n>1</list>");
  auto none = dir + "/none.xml";
  std::string err;
  CHECK(run_cli_stderr("validate --schema " + xsd + " " + none + " " + bad,
                       err) == 2);
  CHECK(lines_of(err).size() == 3); // one for none.xml, two for bad.xml
  CHECK(run_cli("validate --schema " + xsd + " " + bad + " " + malformed) == 5);
  CHECK(run_cli("validate --schema " + xsd + " " + malformed + " " + bad) == 3);
  cleanup_dir(dir);
}

TEST_CASE("validate: an RNG schema", "[cli][validate][rng]") {
  auto dir = make_tmp_dir("validate_rng");
  auto rng = write_file(
      dir, "s.rng",
      "<grammar xmlns=\"http://relaxng.org/ns/structure/1.0\">"
      "<start><ref name=\"list\"/></start>"
      "<define name=\"list\"><element name=\"list\"><oneOrMore>"
      "<element name=\"n\"><data type=\"int\""
      " datatypeLibrary=\"http://www.w3.org/2001/XMLSchema-datatypes\"/>"
      "</element></oneOrMore></element></define></grammar>");
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", bad_xml);
  CHECK(run_cli("validate --schema " + rng + " " + good) == 0);
  CHECK(run_cli("validate --schema " + rng + " " + bad) == 5);
  cleanup_dir(dir);
}

TEST_CASE("validate: a DTD schema", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_dtd");
  auto dtd = write_file(dir, "s.dtd",
                        "<!ELEMENT list (n+)>\n<!ELEMENT n (#PCDATA)>\n");
  auto good = write_file(dir, "good.xml", good_xml);
  auto bad = write_file(dir, "bad.xml", "<list><x/></list>");
  CHECK(run_cli("validate --schema " + dtd + " " + good) == 0);
  CHECK(run_cli("validate --schema " + dtd + " " + bad) == 5);
  cleanup_dir(dir);
}

TEST_CASE("validate: two schema files", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_two");
  auto a = write_file(dir, "a.xsd", list_xsd);
  auto b =
      write_file(dir, "b.xsd",
                 "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
                 "<xs:element name=\"other\" type=\"xs:string\"/></xs:schema>");
  auto doc = write_file(dir, "d.xml", "<other>text</other>");
  CHECK(run_cli("validate --schema " + a + " --schema " + b + " " + doc) == 0);
  cleanup_dir(dir);
}

TEST_CASE("validate --pattern-engine", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_engine");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", good_xml);
  CHECK(run_cli("validate --pattern-engine std-regex --schema " + xsd + " " +
                doc) == 0);
  CHECK(run_cli("validate --pattern-engine nonsense --schema " + xsd + " " +
                doc) == 1);
#ifdef XB_TEST_HAS_RE2
  CHECK(run_cli("validate --pattern-engine re2 --schema " + xsd + " " + doc) ==
        0);
  // A Unicode category escape: only RE2 can compile it.
  auto upper = write_file(
      dir, "upper.xsd",
      "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
      "<xs:element name=\"a\"><xs:simpleType>"
      "<xs:restriction base=\"xs:string\"><xs:pattern value=\"\\p{Lu}+\"/>"
      "</xs:restriction></xs:simpleType></xs:element></xs:schema>");
  auto abc = write_file(dir, "abc.xml", "<a>ABC</a>");
  CHECK(run_cli("validate --pattern-engine re2 --schema " + upper + " " +
                abc) == 0);
  CHECK(run_cli("validate --pattern-engine std-regex --schema " + upper + " " +
                abc) == 3);
  // Without the option, the engine is RE2 (SECURITY.md).
  CHECK(run_cli("validate --schema " + upper + " " + abc) == 0);
#else
  CHECK(run_cli("validate --pattern-engine re2 --schema " + xsd + " " + doc) ==
        1);
#endif
  cleanup_dir(dir);
}

TEST_CASE("validate: usage errors exit 1", "[cli][validate]") {
  auto dir = make_tmp_dir("validate_usage");
  auto xsd = write_file(dir, "s.xsd", list_xsd);
  auto doc = write_file(dir, "d.xml", good_xml);
  CHECK(run_cli("validate --unknown-option " + doc) == 1);
  CHECK(run_cli("validate " + doc) == 1);          // no schema
  CHECK(run_cli("validate --schema " + xsd) == 1); // no document
  CHECK(run_cli("validate") == 1);
  cleanup_dir(dir);
}

TEST_CASE("generate --header-only works with .rnc", "[cli][generate][rng]") {
  std::string out_dir = make_tmp_dir("gen_rnc_header_only");
  cleanup_dir(out_dir);

  int rc = run_cli("generate --header-only -o " + out_dir + " " + schema_dir +
                   "/test-addressbook.rnc");
  CHECK(rc == 0);

  bool found_hpp = false;
  bool found_cpp = false;
  if (fs::exists(out_dir)) {
    for (const auto& entry : fs::directory_iterator(out_dir)) {
      auto ext = entry.path().extension().string();
      if (ext == ".hpp") found_hpp = true;
      if (ext == ".cpp") found_cpp = true;
    }
  }
  CHECK(found_hpp);
  CHECK_FALSE(found_cpp);

  cleanup_dir(out_dir);
}

TEST_CASE("generate lists and writes an opt-in compiled grammar",
          "[cli][generate]") {
  const auto dir = make_tmp_dir("gen_grammar");
  const auto options = "generate --generate-grammar -o " + dir + " " +
                       schema_dir + "/xb-typemap.xsd";
  std::string outputs;
  REQUIRE(run_cli_stdout(options + " --list-outputs", outputs) == 0);
  CHECK(outputs.find("xb_grammar.hpp") != std::string::npos);
  REQUIRE(run_cli(options) == 0);
  CHECK(fs::exists(fs::path(dir) / "xb_grammar.hpp"));
  cleanup_dir(dir);
}

TEST_CASE(
    "binary validation level controls views, nested elements and dispatch",
    "[cli][binary]") {
  auto dir = make_tmp_dir("validation_level");
  std::ofstream(dir + "/sample.xml") << R"(
<encoding xmlns="http://xb.dev/encoding" target-namespace="urn:probe">
<defaults byte-order="big-endian" alignment="1"/>
<framing name="Header"><field name="kind" bits="8"/><discriminant field="kind"/></framing>
<message name="Item" type="Item" framing="Header" discriminant-value="1"><field name="x" bits="8"/></message>
<message name="Stream" type="Stream"><field name="count" bits="8"/><repeat count-field="count" element-type="Item"/></message>
</encoding>
)";
  const auto command =
      "generate --binary-only --encoding=" + dir + "/sample.xml -o " + dir;
  for (std::string level : {"structural", "discriminant", "full", ""}) {
    CAPTURE(level);
    REQUIRE(run_cli(command +
                    (level.empty() ? "" : " --validation-level=" + level)) ==
            0);
    if (level.empty()) level = "full";
    std::ofstream out(dir + "/probe.cpp");
    out << R"(#include "wire_types.hpp"
#include <type_traits>
using namespace probe;
constexpr auto level=xb::wire::validation_level::)"
        << level << R"(;
static_assert(std::is_same_v<Item_view<>, Item_view<level>>);
static_assert(std::is_same_v<Item_mutable_view<>, Item_mutable_view<level>>);
static_assert(std::is_same_v<decltype(std::declval<Stream_view<>>().element(0)), Item_view<level>>);
static_assert(std::is_same_v<decltype(std::declval<Stream_mutable_view<>>().element(0)), Item_mutable_view<level>>);
static_assert(std::is_same_v<decltype(std::declval<Stream_owned>().element(0)), Item_mutable_view<level>>);
static_assert(std::is_same_v<decltype(discriminate({})), std::variant<Item_view<level>>>);
)";
    out.close();
    CHECK(std::system((probe_compiler + "-fsyntax-only " + dir + "/probe.cpp")
                          .c_str()) == 0);
  }
  CHECK(run_cli(command + " --validation-level=unknown") == 1);
  cleanup_dir(dir);
}

TEST_CASE(
    "anonymous type collisions are resolved automatically and accept a prefix",
    "[cli][generate]") {
  auto dir = make_tmp_dir("anonymous_prefix");
  const auto file = dir + "/collision.xsd";
  std::ofstream(file)
      << R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema">
<xs:element name="a"><xs:complexType/></xs:element>
<xs:complexType name="a_type"/>
</xs:schema>)";
  const auto cmd = "generate --header-only -o " + dir + " " + file;
  REQUIRE(run_cli(cmd) == 0);
  {
    std::ifstream header(dir + "/generated.hpp");
    std::string code{std::istreambuf_iterator<char>(header), {}};
    CHECK(code.find("struct a_type_2") != std::string::npos);
  }
  REQUIRE(run_cli(cmd + " --anonymous-type-prefix=local_") == 0);
  std::ifstream header(dir + "/generated.hpp");
  std::string code{std::istreambuf_iterator<char>(header), {}};
  CHECK(code.find("struct local_a_type") != std::string::npos);
  CHECK(code.find("struct a_type") != std::string::npos);
  cleanup_dir(dir);
}

TEST_CASE("unsupported XSD mappings stop generation before writing files",
          "[cli][generate]") {
  auto dir = make_tmp_dir("missing_mappings");
  for (std::string type : {"gYear", "gYearMonth", "gMonth", "gMonthDay", "gDay",
                           "NOTATION", "anyAtomicType"}) {
    for (bool in_union : {true, false}) {
      CAPTURE(type, in_union);
      const auto component =
          in_union ? "<xs:simpleType name='Sample'><xs:union memberTypes='xs:" +
                         type + " xs:int'/></xs:simpleType>"
                   : "<xs:element name='Sample' type='xs:" + type + "'/>";
      std::ofstream(dir + "/schema.xsd")
          << "<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'>" +
                 component + "</xs:schema>";
      const auto cmd = xb_cli + " generate -o " + dir + "/out " + dir +
                       "/schema.xsd 2>" + dir + "/err";
      CHECK(exit_code(std::system(cmd.c_str())) == 4);
      std::ifstream err(dir + "/err");
      std::string message{std::istreambuf_iterator<char>(err), {}};
      CHECK(message.find(type) != std::string::npos);
      CHECK(message.find("Sample") != std::string::npos);
      CHECK_FALSE(fs::exists(dir + "/out/generated.hpp"));
    }
  }
  cleanup_dir(dir);
}

TEST_CASE("binary views enforce inherited integer bounds",
          "[cli][binary][bounds]") {
  auto dir = make_tmp_dir("binary_bounds");
  std::ofstream(dir + "/schema.xsd")
      << R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:sensor" xmlns="urn:sensor">
<xs:simpleType name="Base"><xs:restriction base="xs:unsignedShort"><xs:minInclusive value="2"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Range"><xs:restriction base="Base"><xs:maxInclusive value="100"/></xs:restriction></xs:simpleType>
<xs:complexType name="Reading"><xs:sequence><xs:element name="id" type="xs:unsignedShort"/><xs:element name="qty" type="Range"/></xs:sequence></xs:complexType>
<xs:complexType name="Batch"><xs:sequence><xs:element name="count" type="xs:unsignedByte"/><xs:element name="item" type="Reading" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
<xs:complexType name="Stream"><xs:sequence><xs:element name="item" type="Reading" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
</xs:schema>
)";
  std::ofstream(dir + "/sample.xml")
      << R"(<encoding xmlns="http://xb.dev/encoding" target-namespace="urn:sensor">
<defaults byte-order="big-endian" alignment="1"/>
<message name="Reading" type="Reading"><field name="id" bits="16"/><field name="qty" bits="16"/></message>
<message name="Batch" type="Batch"><field name="count" bits="8"/><repeat count-field="count" element-type="Reading"/></message>
<message name="Stream" type="Stream"><repeat element-type="Reading"/></message>
</encoding>
)";
  const auto cmd = "generate --header-only --encoding=" + dir +
                   "/sample.xml -o " + dir + " " + dir + "/schema.xsd";
  REQUIRE(run_cli(cmd) == 0);
  std::ofstream(dir + "/probe.cpp") << R"(#include "wire_types.hpp"
#include <array>
#include <cassert>
using namespace sensor;
using enum xb::wire::validation_level;
template<class F> bool rejects(F f) {
  try { f(); } catch (const std::runtime_error&) { return true; }
  return false;
}
int main() {
  std::array<std::byte, 9> batch{};
  batch[0]=std::byte{2};
  batch[4]=std::byte{2};
  auto stream = std::span(batch).subspan(1);
  assert(rejects([&]{ Batch_view<> v(batch); }));
  assert(rejects([&]{ Batch_mutable_view<> v(batch); }));
  assert(rejects([&]{ Stream_view<> v(stream); }));
  assert(rejects([&]{ Stream_mutable_view<> v(stream); }));
  assert(Batch_view<structural>(batch).element(1).qty()==0);
  assert(rejects([&]{ Batch_view<structural> v{std::span(batch).first(8)}; }));
  assert(rejects([&]{ Stream_view<structural> v(stream.first(7)); }));
  batch[0]=std::byte{1};
  Batch_mutable_view<> checked(batch);
  auto original=batch;
  assert(rejects([&]{ checked.set_count(2); }));
  assert(rejects([&]{ checked.set_count(3); }));
  assert(batch==original);
  assert(rejects([&]{ checked.element(1); }));
  batch[8]=std::byte{3};
  checked.set_count(2);
  assert(Batch_view<>(batch).element(1).qty()==3);
  assert(rejects([&]{ checked.element(1).set_qty(1); }));
  assert(batch[8]==std::byte{3});
  Stream_view<> valid(stream);
  std::array<std::byte, 4> bytes{};
  assert(rejects([&]{ Reading_view<> v(bytes); }));
  assert(rejects([&]{ Reading_mutable_view<> v(bytes); }));
  assert(Reading_view<structural>(bytes).qty()==0);
  assert(Reading_view<discriminant>(bytes).qty()==0);
  auto draft = Reading_mutable_view<>::begin_message(bytes);
  assert(rejects([&]{ draft.finalize(); }));
  draft.set_qty(2);
  auto view = draft.finalize();
  for (int v : {2,100}) {
    view.set_qty(v);
    assert(Reading_view<>(bytes).qty()==v);
    for (int bad : {1,101}) {
      auto before = bytes;
      assert(rejects([&]{ view.set_qty(bad); }));
      assert(bytes==before);
    }
  }
}
)";
  REQUIRE(std::system((probe_compiler + dir + "/probe.cpp -o " + dir + "/probe")
                          .c_str()) == 0);
  CHECK(std::system((dir + "/probe").c_str()) == 0);
  std::ofstream(dir + "/schema.xsd")
      << R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:sensor" xmlns="urn:sensor">
<xs:simpleType name="Base"><xs:restriction base="xs:unsignedShort"><xs:minInclusive value="2"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Range"><xs:restriction base="Base"><xs:pattern value="[0-9]+"/></xs:restriction></xs:simpleType>
<xs:complexType name="Reading"><xs:sequence><xs:element name="id" type="xs:unsignedShort"/><xs:element name="qty" type="Range"/></xs:sequence></xs:complexType>
<xs:complexType name="Batch"><xs:sequence><xs:element name="count" type="xs:unsignedByte"/><xs:element name="item" type="Reading" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
<xs:complexType name="Stream"><xs:sequence><xs:element name="item" type="Reading" maxOccurs="unbounded"/></xs:sequence></xs:complexType>
</xs:schema>
)";
  REQUIRE(exit_code(std::system(
              (xb_cli + " " + cmd + " 2>" + dir + "/err").c_str())) != 0);
  std::ifstream err(dir + "/err");
  std::string message{std::istreambuf_iterator<char>(err), {}};
  CHECK(message.find("qty") != std::string::npos);
  CHECK(message.find("pattern") != std::string::npos);
  cleanup_dir(dir);
}

TEST_CASE("unsupported conversions leave existing generation output untouched",
          "[cli][generate][preflight]") {
  const auto dir = make_tmp_dir("preflight");
  fs::create_directories(dir + "/out");
  std::ofstream(dir + "/out/generated.hpp") << "sentinel";
  std::ofstream(dir + "/mapping.xml")
      << R"(<xb:typemap xmlns:xb="http://xb.dev/typemap">
    <xb:mapping xsd-type="NOTATION" cpp-type="std::string" cpp-header="&lt;string&gt;"/>
  </xb:typemap>)";
  for (const auto& [declaration, detail] :
       std::vector<std::pair<std::string, std::string>>{
           {"<xs:element name='Sample'><xs:simpleType><xs:list "
            "itemType='xs:gMonth'/></xs:simpleType></xs:element>",
            "gMonth"},
           {"<xs:element name='Sample'><xs:complexType><xs:assert "
            "test='fn:unknown(.)'/></xs:complexType></xs:element>",
            "assertion"},
           {"<xs:simpleType name='Sample'><xs:restriction base='xs:QName'>"
            "<xs:pattern value='.*'/></xs:restriction></xs:simpleType>",
            "QName"},
           {"<xs:simpleType name='Sample'><xs:restriction base='xs:QName'>"
            "<xs:enumeration value='xs:x'/></xs:restriction></xs:simpleType>",
            "QName"},
           {"<xs:element name='Sample' type='xs:NOTATION'/>", "NOTATION"},
           {"<xs:simpleType name='Sample'><xs:list "
            "itemType='xs:gMonth'/></xs:simpleType>",
            "gMonth"},
           {"<xs:simpleType name='Sample'><xs:restriction "
            "base='xs:string'><xs:assertion "
            "test='fn:unknown($value)'/></xs:restriction></xs:simpleType>",
            "assertion"},
           {"<xs:complexType name='Sample'><xs:simpleContent><xs:extension "
            "base='xs:gYear'/></xs:simpleContent></xs:complexType>",
            "gYear"}}) {
    CAPTURE(detail);
    std::ofstream(dir + "/schema.xsd")
        << "<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'>"
        << declaration << "</xs:schema>";
    const auto cmd = xb_cli + " generate --type-map=" + dir +
                     "/mapping.xml -o " + dir + "/out " + dir +
                     "/schema.xsd 2>" + dir + "/err";
    CHECK(exit_code(std::system(cmd.c_str())) == 4);
    std::ifstream err(dir + "/err");
    std::string msg{std::istreambuf_iterator<char>(err), {}};
    CHECK(msg.find("Sample") != msg.npos);
    CHECK(msg.find(detail) != msg.npos);
    CHECK(msg.find("#0.") == msg.npos);
    std::ifstream header(dir + "/out/generated.hpp");
    std::string content{std::istreambuf_iterator<char>(header), {}};
    CHECK(content == "sentinel");
    CHECK(!fs::exists(dir + "/out/generated.cpp"));
  }
  cleanup_dir(dir);
}

TEST_CASE("binary views preserve inherited text and integer restrictions",
          "[cli][binary][constraints]") {
  const auto dir = make_tmp_dir("binary_constraints");
  std::ofstream(dir + "/schema.xsd")
      << R"probe(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:sensor" xmlns="urn:sensor">
<xs:simpleType name="Code"><xs:restriction base="xs:string"><xs:minLength value="2"/><xs:maxLength value="3"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Side"><xs:restriction base="Code"><xs:enumeration value="AB"/><xs:enumeration value="XYZ"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Small"><xs:restriction base="xs:short"><xs:totalDigits value="2"/></xs:restriction></xs:simpleType>
<xs:simpleType name="Count"><xs:restriction base="Small"><xs:enumeration value="-2"/><xs:enumeration value="90"/></xs:restriction></xs:simpleType>
<xs:complexType name="Sample"><xs:sequence><xs:element name="code" type="Code"/><xs:element name="side" type="Side"/><xs:element name="count" type="Count"/><xs:element name="small" type="Small"/></xs:sequence></xs:complexType>
</xs:schema>
)probe";
  std::ofstream(dir + "/msg.xml")
      << R"probe(<encoding xmlns="http://xb.dev/encoding" target-namespace="urn:sensor">
<defaults byte-order="big-endian" alignment="1" string-padding="null"/>
<message name="Sample" type="Sample"><field name="code" bits="32" encoding="ascii"/><field name="side" bits="32" encoding="ascii"/><field name="count" bits="16" encoding="twos-complement"/><field name="small" bits="16" encoding="twos-complement"/></message>
</encoding>
)probe";
  std::ofstream(dir + "/probe.cpp") << R"probe(#include "wire_types.hpp"
#include <array>
#include <cassert>
using namespace sensor;
using enum xb::wire::validation_level;
template<class F> bool rejects(F f) {
  try { f(); } catch (const std::runtime_error&) { return true; }
  return false;
}
int main() {
  std::array<std::byte, 12> bytes{};
  auto draft = Sample_mutable_view<>::begin_message(bytes);
  draft.set_code("AB");
  draft.set_side("XYZ");
  draft.set_count(-2);
  draft.set_small(99);
  auto view = draft.finalize();
  assert(view.code()=="AB" && view.side()=="XYZ");
  view.set_code("ABC");
  view.set_side("AB");
  view.set_count(90);
  view.set_small(-99);
  const auto before = bytes;
  for (auto bad : {"","A","ABCD","ABCDX"}) {
    assert(rejects([&]{ view.set_code(bad); }));
    assert(bytes==before);
  }
  assert(rejects([&]{ view.set_side("XY"); }));
  assert(rejects([&]{ view.set_count(3); }));
  assert(rejects([&]{ view.set_small(-100); }));
  assert(rejects([&]{ view.set_small(100); }));
  assert(bytes==before);
  draft.set_side("XY");
  assert(Sample_view<structural>(bytes).side()=="XY");
  assert(rejects([&]{ Sample_view<> v(bytes); }));
  assert(rejects([&]{ Sample_mutable_view<> v(bytes); }));
  assert(rejects([&]{ draft.finalize(); }));
}
)probe";
  REQUIRE(run_cli("generate --header-only --encoding=" + dir + "/msg.xml -o " +
                  dir + " " + dir + "/schema.xsd") == 0);
  REQUIRE(std::system((probe_compiler + dir + "/probe.cpp -o " + dir + "/probe")
                          .c_str()) == 0);
  CHECK(std::system((dir + "/probe").c_str()) == 0);
  cleanup_dir(dir);
}
