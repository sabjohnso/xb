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

static std::string
make_tmp_dir(const std::string& name) {
  auto dir = fs::temp_directory_path() / ("xb_cli_" + name);
  fs::create_directories(dir);
  return dir.string();
}

static void
cleanup_dir(const std::string& path) {
  fs::remove_all(path);
}

static int
run_cli_stdout(const std::string& args, std::string& stdout_output) {
  auto tmp = fs::temp_directory_path() / "xb_cli_stdout.txt";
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
  auto base = fs::temp_directory_path() / "xb_cli_mkdir_test";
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
    auto tmp = fs::temp_directory_path() / "xb_cli_stderr.txt";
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
