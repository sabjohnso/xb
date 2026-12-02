#include "feature_log.hpp"
#include "feature_log_testing.hpp"

#include <xb/dtd_parser.hpp>
#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_parser.hpp>
#include <xb/schema_parser.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace xb;
namespace fs = std::filesystem;

namespace {

  const std::string xsd_text =
      "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">"
      "<xs:element name=\"a\" type=\"xs:int\"/></xs:schema>";
  const std::string rng_text =
      "<element name=\"a\" xmlns=\"http://relaxng.org/ns/structure/1.0\">"
      "<text/></element>";
  const std::string dtd_text = "<!ELEMENT a (#PCDATA)>\n";
  const std::string rnc_text = "start = element a { text }\n";
  const std::string instance_text = "<a xmlns=\"urn:x\">1</a>";

  const std::string xsd_uri = "http://www.w3.org/2001/XMLSchema";
  const std::string rng_uri = "http://relaxng.org/ns/structure/1.0";

  std::string
  slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in),
            std::istreambuf_iterator<char>()};
  }

  // The log directory of one test: a new directory in the temporary
  // directory. The variable names it while the object lives. The
  // destructor unsets the variable and removes the directory (or file).
  class log_directory {
  public:
    explicit log_directory(const std::string& name)
        : path_(fs::temp_directory_path() / ("xb_feature_log_" + name)) {
      fs::remove_all(path_);
      setenv("XB_FEATURE_LOG", path_.c_str(), 1);
      feature_log::reload_from_environment();
    }

    ~log_directory() {
      unsetenv("XB_FEATURE_LOG");
      feature_log::reload_from_environment();
      fs::remove_all(path_);
    }

    log_directory(const log_directory&) = delete;
    log_directory&
    operator=(const log_directory&) = delete;

    const fs::path&
    path() const {
      return path_;
    }

    // The files of the directory: file name extension to the texts.
    std::multimap<std::string, std::string>
    files() const {
      std::multimap<std::string, std::string> result;
      if (fs::is_directory(path_)) {
        for (const auto& entry : fs::directory_iterator(path_))
          result.emplace(entry.path().extension().string(),
                         slurp(entry.path()));
      }
      return result;
    }

  private:
    fs::path path_;
  };

  void
  parse_xsd(const std::string& text) {
    expat_reader reader(text);
    schema_parser parser;
    parser.parse(reader);
  }

  void
  parse_rng(const std::string& text) {
    expat_reader reader(text);
    rng_xml_parser parser;
    parser.parse(reader);
  }

} // namespace

TEST_CASE("the feature log writes each schema language with its extension",
          "[feature_log]") {
  log_directory log("languages");
  parse_xsd(xsd_text);
  parse_rng(rng_text);
  dtd_parser().parse(dtd_text);
  rng_compact_parser().parse(rnc_text);

  const auto files = log.files();
  REQUIRE(files.size() == 4);
  CHECK(files.find(".xsd")->second == xsd_text);
  CHECK(files.find(".rng")->second == rng_text);
  CHECK(files.find(".dtd")->second == dtd_text);
  CHECK(files.find(".rnc")->second == rnc_text);

  // The name of a file is the hash of the text and the extension.
  const std::vector<std::pair<std::string, std::string>> expected{
      {xsd_text, ".xsd"},
      {rng_text, ".rng"},
      {dtd_text, ".dtd"},
      {rnc_text, ".rnc"}};
  for (const auto& [text, extension] : expected) {
    const fs::path file =
        log.path() / (feature_log::hash_name(text) + extension);
    CHECK(slurp(file) == text);
  }
}

TEST_CASE("the feature log writes one file for a text that xb reads many "
          "times",
          "[feature_log]") {
  log_directory log("twice");
  parse_xsd(xsd_text);
  parse_xsd(xsd_text);
  dtd_parser().parse(dtd_text);
  dtd_parser().parse(dtd_text);
  CHECK(log.files().size() == 2);
}

TEST_CASE("the feature log writes two files for two texts", "[feature_log]") {
  log_directory log("distinct");
  parse_xsd(xsd_text);
  parse_xsd(xsd_text + "\n");
  CHECK(log.files().size() == 2);
}

TEST_CASE("the feature log ignores an instance document", "[feature_log]") {
  log_directory log("instance");
  expat_reader reader(instance_text);
  CHECK(log.files().empty());
}

TEST_CASE("without XB_FEATURE_LOG the feature log writes nothing",
          "[feature_log]") {
  // The variable names a real directory first, so a log that stays on
  // would write into it.
  const fs::path path = fs::temp_directory_path() / "xb_feature_log_unset";
  fs::remove_all(path);
  fs::create_directories(path);
  setenv("XB_FEATURE_LOG", path.c_str(), 1);
  feature_log::reload_from_environment();
  unsetenv("XB_FEATURE_LOG");
  feature_log::reload_from_environment();
  parse_xsd(xsd_text);
  parse_rng(rng_text);
  dtd_parser().parse(dtd_text);
  rng_compact_parser().parse(rnc_text);
  CHECK(fs::is_empty(path));
  fs::remove_all(path);
}

TEST_CASE("the feature log reads the variable one time until it reloads",
          "[feature_log]") {
  log_directory second("once_second");
  log_directory first("once_first");

  // The variable changes, but the log does not read it again.
  setenv("XB_FEATURE_LOG", second.path().c_str(), 1);
  parse_xsd(xsd_text);
  CHECK(first.files().size() == 1);
  CHECK_FALSE(fs::exists(second.path()));

  // After a reload the log writes into the new directory.
  feature_log::reload_from_environment();
  parse_xsd(xsd_text + "\n");
  CHECK(first.files().size() == 1);
  CHECK(second.files().size() == 1);
}

TEST_CASE("the writer reports a failure to write", "[feature_log]") {
  // The directory cannot exist: a file has its name.
  log_directory log("blocked");
  { std::ofstream(log.path()) << "x"; }

  CHECK(feature_log::write_text(log.path().string(), "text", ".dtd", "name") ==
        feature_log::write_result::failed);
  // The program goes on, and the file stays as it was.
  CHECK_NOTHROW(parse_xsd(xsd_text));
  CHECK_NOTHROW(dtd_parser().parse(dtd_text));
  CHECK(slurp(log.path()) == "x");
}

TEST_CASE("the writer keeps both texts that have the same name",
          "[feature_log]") {
  log_directory log("collision");
  const std::string directory = log.path().string();
  using feature_log::write_result;
  using feature_log::write_text;

  CHECK(write_text(directory, "A", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "A", ".dtd", "h") == write_result::present);
  // A collision: another text with the same name.
  CHECK(write_text(directory, "B", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "B", ".dtd", "h") == write_result::present);
  CHECK(write_text(directory, "A", ".dtd", "h") == write_result::present);

  const auto files = log.files();
  REQUIRE(files.size() == 2);
  std::set<std::string> texts;
  for (const auto& [extension, text] : files) {
    CHECK(extension == ".dtd");
    texts.insert(text);
  }
  CHECK(texts == std::set<std::string>{"A", "B"});
}

TEST_CASE("the writer leaves no temporary file", "[feature_log]") {
  log_directory log("temporary");
  REQUIRE(feature_log::write_text(log.path().string(), "A", ".rnc", "h") ==
          feature_log::write_result::written);
  std::size_t count = 0;
  for (const auto& entry : fs::directory_iterator(log.path())) {
    CHECK(entry.path().extension() == ".rnc");
    ++count;
  }
  CHECK(count == 1);
}

TEST_CASE("the same text as .xsd and as .dtd gives two files",
          "[feature_log]") {
  log_directory log("same_text");
  feature_log::record_xml("same", qname(xsd_uri, "schema"));
  feature_log::record_dtd("same");
  const auto files = log.files();
  REQUIRE(files.size() == 2);
  CHECK(files.count(".xsd") == 1);
  CHECK(files.count(".dtd") == 1);
}

TEST_CASE("an XML document with a root in another namespace gives no file",
          "[feature_log]") {
  log_directory log("other_namespace");
  feature_log::record_xml("other", qname("urn:other", "schema"));
  feature_log::record_xml("none", qname("", "schema"));
  CHECK(log.files().empty());
}

TEST_CASE("the log has one file for each distinct pair of language and text",
          "[feature_log]") {
  // An entry: the language (0 .xsd, 1 .rng, 2 .dtd, 3 .rnc, 4 an XML
  // document in another namespace) and a number that selects the text.
  using entry = std::pair<int, int>;
  const std::vector<std::string> extensions{".xsd", ".rng", ".dtd", ".rnc"};

  CHECK(rc::check([&] {
    const auto count = *rc::gen::inRange(0, 16);
    std::vector<entry> entries;
    for (int i = 0; i < count; ++i)
      entries.emplace_back(*rc::gen::inRange(0, 5), *rc::gen::inRange(0, 4));
    // Repeats, in shuffled order.
    auto logged = entries;
    logged.insert(logged.end(), entries.begin(), entries.end());
    std::mt19937 random(*rc::gen::arbitrary<unsigned>());
    std::shuffle(logged.begin(), logged.end(), random);

    log_directory log("property");
    for (const auto& [language, number] : logged) {
      const std::string text = "text " + std::to_string(number);
      switch (language) {
        case 0:
          feature_log::record_xml(text, qname(xsd_uri, "schema"));
          break;
        case 1:
          feature_log::record_xml(text, qname(rng_uri, "grammar"));
          break;
        case 2:
          feature_log::record_dtd(text);
          break;
        case 3:
          feature_log::record_compact(text);
          break;
        default:
          feature_log::record_xml(text, qname("urn:other", "schema"));
          break;
      }
    }

    std::set<std::pair<std::string, std::string>> expected;
    for (const auto& [language, number] : entries) {
      if (language < 4)
        expected.emplace(extensions[static_cast<std::size_t>(language)],
                         "text " + std::to_string(number));
    }
    std::set<std::pair<std::string, std::string>> actual;
    const auto files = log.files();
    for (const auto& file : files)
      actual.insert(file);
    RC_ASSERT(files.size() == expected.size());
    RC_ASSERT(actual == expected);
  }));
}

TEST_CASE("the writer keeps three texts that have the same name",
          "[feature_log]") {
  log_directory log("three_texts");
  const std::string directory = log.path().string();
  using feature_log::write_result;
  using feature_log::write_text;

  CHECK(write_text(directory, "A", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "B", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "C", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "C", ".dtd", "h") == write_result::present);
  CHECK(write_text(directory, "A", ".dtd", "h") == write_result::present);

  CHECK(slurp(log.path() / "h.dtd") == "A");
  CHECK(slurp(log.path() / "h-1.dtd") == "B");
  CHECK(slurp(log.path() / "h-2.dtd") == "C");
  CHECK(log.files().size() == 3);
}

TEST_CASE("the writer treats a file of another size as another text",
          "[feature_log]") {
  log_directory log("sizes");
  const std::string directory = log.path().string();
  using feature_log::write_result;
  using feature_log::write_text;

  CHECK(write_text(directory, "ABC", ".dtd", "h") == write_result::written);
  // The shorter text is a prefix of the file, and the longer text has the
  // file as its prefix. Neither is the text of the file.
  CHECK(write_text(directory, "AB", ".dtd", "h") == write_result::written);
  CHECK(write_text(directory, "ABCD", ".dtd", "h") == write_result::written);
  CHECK(slurp(log.path() / "h.dtd") == "ABC");
  CHECK(slurp(log.path() / "h-1.dtd") == "AB");
  CHECK(slurp(log.path() / "h-2.dtd") == "ABCD");
}

TEST_CASE("the writer fails when every name holds another text",
          "[feature_log]") {
  log_directory log("exhausted");
  const std::string directory = log.path().string();
  using feature_log::max_name_attempts;
  using feature_log::write_result;
  using feature_log::write_text;

  for (int attempt = 0; attempt < max_name_attempts; ++attempt) {
    const std::string name =
        attempt == 0 ? "h" : "h-" + std::to_string(attempt);
    REQUIRE(write_text(directory, "other " + std::to_string(attempt), ".dtd",
                       name) == write_result::written);
  }
  REQUIRE(log.files().size() == static_cast<std::size_t>(max_name_attempts));

  CHECK(write_text(directory, "new", ".dtd", "h") == write_result::failed);
  CHECK(log.files().size() == static_cast<std::size_t>(max_name_attempts));
  // A text that is in a file is still present.
  CHECK(write_text(directory, "other 7", ".dtd", "h") == write_result::present);
}

namespace {

  // Sets a hook for the life of the object. The hook acts one time, for the
  // first name that write_text found missing.
  class one_shot_hook {
  public:
    explicit one_shot_hook(std::function<void(const std::string&)> action)
        : previous_(feature_log::set_before_publish_hook(
              [action = std::move(action),
               fired = false](const std::string& path) mutable {
                if (!fired) {
                  fired = true;
                  action(path);
                }
              })) {}

    ~one_shot_hook() {
      feature_log::set_before_publish_hook(std::move(previous_));
    }

    one_shot_hook(const one_shot_hook&) = delete;
    one_shot_hook&
    operator=(const one_shot_hook&) = delete;

  private:
    feature_log::before_publish_hook previous_;
  };

  void
  write_file_at(const std::string& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
  }

} // namespace

TEST_CASE("another process writes the same text between the check and the "
          "link",
          "[feature_log]") {
  log_directory log("race_same");
  one_shot_hook hook([](const std::string& path) { write_file_at(path, "A"); });

  CHECK(feature_log::write_text(log.path().string(), "A", ".dtd", "h") ==
        feature_log::write_result::present);
  CHECK(log.files().size() == 1);
  CHECK(slurp(log.path() / "h.dtd") == "A");
}

TEST_CASE("another process takes the name between the check and the link",
          "[feature_log]") {
  log_directory log("race_other");
  one_shot_hook hook([](const std::string& path) { write_file_at(path, "B"); });

  CHECK(feature_log::write_text(log.path().string(), "A", ".dtd", "h") ==
        feature_log::write_result::written);
  CHECK(slurp(log.path() / "h.dtd") == "B");
  CHECK(slurp(log.path() / "h-1.dtd") == "A");
  CHECK(log.files().size() == 2);
}

TEST_CASE("the writer removes the temporary file after a failed link",
          "[feature_log]") {
  // A symbolic link without a target holds the name. The name does not
  // exist for the log, but the link step cannot replace it.
  log_directory log("failed_link");
  fs::create_directories(log.path());
  fs::create_symlink(log.path() / "no_such_target", log.path() / "h.dtd");

  CHECK(feature_log::write_text(log.path().string(), "A", ".dtd", "h") ==
        feature_log::write_result::failed);

  std::vector<std::string> names;
  for (const auto& entry : fs::directory_iterator(log.path()))
    names.push_back(entry.path().filename().string());
  CHECK(names == std::vector<std::string>{"h.dtd"});
}

TEST_CASE("hash_name has known answers", "[feature_log]") {
  // The FNV-1a (64 bit) hashes of the empty text (the offset basis) and of
  // "a" (the published test vectors of the function).
  CHECK(feature_log::hash_name("") == "cbf29ce484222325");
  CHECK(feature_log::hash_name("a") == "af63dc4c8601ec8c");
  // A byte of 0x80 or more takes part as an unsigned value.
  CHECK(feature_log::hash_name("\xff") == "af64724c8602eb6e");
}

namespace {

  // The reference FNV-1a (64 bit), written the plain way.
  std::string
  reference_hash(const std::string& text) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const char c : text) {
      hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
      hash *= 1099511628211ULL;
    }
    char buffer[17];
    std::snprintf(buffer, sizeof buffer, "%016llx",
                  static_cast<unsigned long long>(hash));
    return buffer;
  }

} // namespace

TEST_CASE("hash_name equals the reference FNV-1a", "[feature_log]") {
  CHECK(rc::check([] {
    const auto text = *rc::gen::arbitrary<std::string>();
    RC_ASSERT(feature_log::hash_name(text) == reference_hash(text));
  }));
  // Bytes of 0x80 or more only.
  CHECK(rc::check([] {
    auto text = *rc::gen::arbitrary<std::string>();
    for (char& c : text)
      c = static_cast<char>(static_cast<unsigned char>(c) | 0x80);
    RC_ASSERT(feature_log::hash_name(text) == reference_hash(text));
  }));
}

TEST_CASE("hash_name gives 16 lowercase hexadecimal characters",
          "[feature_log]") {
  CHECK(rc::check([] {
    const auto text = *rc::gen::arbitrary<std::string>();
    const std::string name = feature_log::hash_name(text);
    RC_ASSERT(name.size() == 16);
    RC_ASSERT(std::all_of(name.begin(), name.end(), [](char c) {
      return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    }));
    RC_ASSERT(feature_log::hash_name(text) == name);
  }));
}

TEST_CASE("parallel writers give one file for each distinct pair of "
          "extension and text",
          "[feature_log]") {
  // An entry: the extension (an index), a number that selects the text, and
  // whether the name is one name that other texts share.
  struct entry {
    int extension;
    int number;
    bool shared_name;
  };

  const std::vector<std::string> extensions{".xsd", ".rng", ".dtd", ".rnc"};
  constexpr int thread_count = 4;

  CHECK(rc::check([&] {
    const auto count = *rc::gen::inRange(1, 24);
    std::vector<entry> entries;
    for (int i = 0; i < count; ++i)
      entries.push_back({*rc::gen::inRange(0, 4), *rc::gen::inRange(0, 6),
                         *rc::gen::arbitrary<bool>()});
    // One text has one kind of name: the pair of extension and number
    // selects whether the name is shared.
    for (auto& e : entries)
      e.shared_name = e.number % 2 == 0;
    const unsigned seed = *rc::gen::arbitrary<unsigned>();

    log_directory log("parallel");
    const std::string directory = log.path().string();
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < thread_count; ++t) {
      threads.emplace_back([&, t] {
        // Each thread writes every entry two times, in its own order.
        auto mine = entries;
        mine.insert(mine.end(), entries.begin(), entries.end());
        std::mt19937 random(seed + static_cast<unsigned>(t));
        std::shuffle(mine.begin(), mine.end(), random);
        for (const auto& e : mine) {
          const std::string text = "text " + std::to_string(e.number);
          const std::string name =
              e.shared_name ? "shared" : feature_log::hash_name(text);
          const auto result = feature_log::write_text(
              directory, text,
              extensions[static_cast<std::size_t>(e.extension)], name);
          if (result == feature_log::write_result::failed) ++failures;
        }
      });
    }
    for (auto& thread : threads)
      thread.join();

    std::set<std::pair<std::string, std::string>> expected;
    for (const auto& e : entries)
      expected.emplace(extensions[static_cast<std::size_t>(e.extension)],
                       "text " + std::to_string(e.number));
    std::set<std::pair<std::string, std::string>> actual;
    std::size_t file_count = 0;
    bool temporary_left = false;
    bool complete = true;
    for (const auto& entry : fs::directory_iterator(log.path())) {
      ++file_count;
      // The temporary names of the log start with ".tmp-".
      if (entry.path().filename().string().rfind(".tmp-", 0) == 0)
        temporary_left = true;
      const std::string extension = entry.path().extension().string();
      const std::string content = slurp(entry.path());
      // Each file has a known extension and a complete text.
      const bool known_extension =
          std::find(extensions.begin(), extensions.end(), extension) !=
          extensions.end();
      const bool whole_text = content.size() == 6 &&
                              content.rfind("text ", 0) == 0 &&
                              content[5] >= '0' && content[5] <= '5';
      complete = complete && known_extension && whole_text;
      actual.emplace(extension, content);
    }
    RC_ASSERT(failures == 0);
    RC_ASSERT(!temporary_left);
    RC_ASSERT(complete);
    RC_ASSERT(file_count == expected.size());
    RC_ASSERT(actual == expected);
  }));
}

namespace {

  // A list of texts for the sequential property: arbitrary texts (they can
  // hold NUL and be empty), and prefixes of earlier texts, so that some
  // texts have the size of a file that holds another text.
  std::vector<std::string>
  generate_texts() {
    const auto count = *rc::gen::inRange(1, 8);
    std::vector<std::string> texts;
    for (int i = 0; i < count; ++i) {
      const bool prefix = !texts.empty() && *rc::gen::arbitrary<bool>();
      if (prefix) {
        const std::string& source =
            texts[*rc::gen::inRange<std::size_t>(0, texts.size())];
        texts.push_back(source.substr(
            0, *rc::gen::inRange<std::size_t>(0, source.size() + 1)));
      } else {
        texts.push_back(*rc::gen::arbitrary<std::string>());
      }
    }
    return texts;
  }

} // namespace

TEST_CASE("sequential writes with one name give present exactly for a repeat "
          "and the names h, h-1, h-2 without gaps",
          "[feature_log]") {
  const std::vector<std::string> extensions{".xsd", ".rng", ".dtd", ".rnc"};
  using feature_log::write_result;

  CHECK(rc::check([&] {
    const auto texts = generate_texts();
    const auto call_count = *rc::gen::inRange(0, 24);
    std::vector<std::pair<std::string, std::size_t>> calls;
    for (int i = 0; i < call_count; ++i)
      calls.emplace_back(texts[*rc::gen::inRange<std::size_t>(0, texts.size())],
                         *rc::gen::inRange<std::size_t>(0, 4));

    log_directory log("sequential");
    const std::string directory = log.path().string();
    // The texts that were written, in order, for each extension.
    std::vector<std::vector<std::string>> written(extensions.size());
    for (const auto& [text, extension] : calls) {
      auto& seen = written[extension];
      const bool before =
          std::find(seen.begin(), seen.end(), text) != seen.end();
      const auto result =
          feature_log::write_text(directory, text, extensions[extension], "h");
      RC_ASSERT(result ==
                (before ? write_result::present : write_result::written));
      if (!before) seen.push_back(text);
      // A repeat of the call gives present.
      RC_ASSERT(feature_log::write_text(directory, text, extensions[extension],
                                        "h") == write_result::present);
    }

    // The files: the names h, h-1, ... in the order of the first write.
    std::set<std::string> expected_names;
    for (std::size_t e = 0; e < extensions.size(); ++e) {
      for (std::size_t k = 0; k < written[e].size(); ++k) {
        const std::string name =
            (k == 0 ? std::string("h") : "h-" + std::to_string(k)) +
            extensions[e];
        expected_names.insert(name);
        RC_ASSERT(fs::exists(log.path() / name));
        RC_ASSERT(slurp(log.path() / name) == written[e][k]);
      }
    }
    std::set<std::string> actual_names;
    // Without a call, the log has not made the directory.
    if (fs::is_directory(log.path())) {
      for (const auto& entry : fs::directory_iterator(log.path()))
        actual_names.insert(entry.path().filename().string());
    }
    RC_ASSERT(actual_names == expected_names);
  }));
}
