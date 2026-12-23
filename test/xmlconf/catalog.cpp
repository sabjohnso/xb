#include "catalog.hpp"

#include "doctype.hpp"
#include "suite/file_io.hpp"

#include <xb/expat_reader.hpp>
#include <xb/namespace_uri.hpp>

#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>

namespace xb::xmlconf_suite {

  namespace {

    namespace fs = std::filesystem;

    constexpr std::size_t npos = std::string_view::npos;

    // -- The external entities of the catalog -------------------------------

    using entity_files = std::map<std::string, std::string>;

    bool
    is_space(char c) {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    std::size_t
    skip_spaces(std::string_view text, std::size_t at) {
      while (at < text.size() && is_space(text[at]))
        ++at;
      return at;
    }

    // Reads one declaration "<!ENTITY name SYSTEM "file">" at `at`, if it is
    // one.  Gives the offset after it.
    std::size_t
    read_entity(std::string_view subset, std::size_t at, entity_files& files) {
      const auto name_start = skip_spaces(subset, at + 8);
      const auto name_end = subset.find_first_of(" \t\r\n", name_start);
      const auto system_at = skip_spaces(subset, name_end);
      if (name_end != npos && subset.compare(system_at, 6, "SYSTEM") == 0) {
        const auto quote_at = skip_spaces(subset, system_at + 6);
        const auto close = quote_at < subset.size()
                               ? subset.find(subset[quote_at], quote_at + 1)
                               : npos;
        if (close != npos) {
          files[std::string(subset.substr(name_start, name_end - name_start))] =
              std::string(subset.substr(quote_at + 1, close - quote_at - 1));
          return close + 1;
        }
      }
      return at + 8;
    }

    entity_files
    read_entity_files(std::string_view subset) {
      entity_files files;
      std::size_t at = 0;
      while (at < subset.size()) {
        if (subset.compare(at, 4, "<!--") == 0) {
          const auto close = subset.find("-->", at + 4);
          at = close == npos ? subset.size() : close + 3;
        } else if (subset.compare(at, 8, "<!ENTITY") == 0) {
          at = read_entity(subset, at, files);
        } else {
          ++at;
        }
      }
      return files;
    }

    // The text of an included file, without its XML declaration.
    std::string
    included_text(const fs::path& file) {
      std::string text = suite::read_file(file);
      if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
      if (text.compare(0, 5, "<?xml") == 0) {
        const auto end = text.find("?>");
        if (end != npos) text.erase(0, end + 2);
      }
      return text;
    }

    // The references "&name;" of the entities, replaced by the file texts.
    std::string
    replace_references(const std::string& text, const entity_files& files,
                       const fs::path& dir) {
      std::string out;
      std::size_t at = 0;
      while (at < text.size()) {
        const auto amp = text.find('&', at);
        const auto semicolon = amp == npos ? npos : text.find(';', amp);
        out.append(text, at, amp == npos ? npos : amp - at);
        if (amp == npos) {
          break;
        } else {
          const auto entity =
              semicolon == npos
                  ? files.end()
                  : files.find(text.substr(amp + 1, semicolon - amp - 1));
          if (entity != files.end()) {
            // The catalog itself lists contributor files. Keep even these
            // one-level includes inside the suite before reading any bytes.
            const auto root = fs::canonical(dir.empty() ? "." : dir);
            const auto file = fs::canonical(root / entity->second);
            const auto relative = file.lexically_relative(root);
            if (relative.empty() || *relative.begin() == ".." ||
                !fs::is_regular_file(file))
              throw std::runtime_error("catalog inclusion disallowed: " +
                                       entity->second);
            out += included_text(file);
            at = semicolon + 1;
          } else {
            out += '&';
            at = amp + 1;
          }
        }
      }
      return out;
    }

    // The catalog text with no DOCTYPE and no reference to an external
    // entity.
    std::string
    expand_external_entities(const std::string& text, const fs::path& dir) {
      const auto found = find_doctype(text);
      if (found) {
        const auto files = read_entity_files(found->internal_subset);
        return replace_references(
            text.substr(0, found->begin) + text.substr(found->end), files, dir);
      } else {
        return text;
      }
    }

    // -- The TEST elements --------------------------------------------------

    test_type
    type_from_string(const std::string& text, const std::string& id) {
      if (text == "valid") {
        return test_type::valid;
      } else if (text == "invalid") {
        return test_type::invalid;
      } else if (text == "not-wf") {
        return test_type::not_wf;
      } else if (text == "error") {
        return test_type::error;
      } else {
        throw std::runtime_error("catalog: the test " + id +
                                 " has the unknown type \"" + text + "\"");
      }
    }

    std::string
    attribute(const xml_reader& reader, const char* name) {
      return std::string(reader.attribute_value(qname("", name)));
    }

    // The value of xml:base of the current element, or empty.
    std::string
    base_attribute(const xml_reader& reader) {
      for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
        if (reader.attribute_name(i) == qname(namespace_uri::xml, "base"))
          return std::string(reader.attribute_value(i));
      }
      return "";
    }

    std::string
    first_directory(const fs::path& document, const fs::path& dir) {
      const auto relative = document.lexically_relative(dir);
      return relative.empty() ? std::string() : relative.begin()->string();
    }

    conformance_test
    read_test(const xml_reader& reader, const fs::path& base,
              const fs::path& dir) {
      conformance_test test;
      test.id = attribute(reader, "ID");
      test.type = type_from_string(attribute(reader, "TYPE"), test.id);
      const auto entry = base / base_attribute(reader);
      test.document = (entry / attribute(reader, "URI")).lexically_normal();
      const auto output = attribute(reader, "OUTPUT");
      const auto output3 = attribute(reader, "OUTPUT3");
      if (!output.empty()) test.output = (entry / output).lexically_normal();
      if (!output3.empty()) test.output3 = (entry / output3).lexically_normal();
      test.part = first_directory(test.document, dir.lexically_normal());
      test.recommendation = attribute(reader, "RECOMMENDATION");
      test.edition = attribute(reader, "EDITION");
      test.version = attribute(reader, "VERSION");
      test.namespaces = attribute(reader, "NAMESPACE");
      return test;
    }

    bool
    contains_word(const std::string& words, const std::string& word) {
      std::istringstream in(words);
      std::string each;
      while (in >> each) {
        if (each == word) return true;
      }
      return false;
    }

  } // namespace

  std::vector<conformance_test>
  read_catalog(const fs::path& catalog_file) {
    const auto dir = catalog_file.parent_path();
    const auto text =
        expand_external_entities(suite::read_file(catalog_file), dir);
    std::vector<conformance_test> tests;
    std::vector<fs::path> bases{dir};
    expat_reader reader(text);
    while (reader.read()) {
      const auto& name = reader.name().local_name();
      if (reader.node_type() == xml_node_type::start_element &&
          name == "TESTCASES") {
        bases.push_back(bases.back() / base_attribute(reader));
      } else if (reader.node_type() == xml_node_type::end_element &&
                 name == "TESTCASES") {
        bases.pop_back();
      } else if (reader.node_type() == xml_node_type::start_element &&
                 name == "TEST") {
        tests.push_back(read_test(reader, bases.back(), dir));
      }
    }
    return tests;
  }

  bool
  is_selected(const conformance_test& test) {
    // Namespaces in XML 1.0 and its errata: section 8 requires that a
    // processor reports a violation of the namespace constraints.
    const bool xml10 = test.recommendation.empty() ||
                       test.recommendation.rfind("XML1.0", 0) == 0 ||
                       test.recommendation.rfind("NS1.0", 0) == 0;
    const bool version10 =
        test.version.empty() || contains_word(test.version, "1.0");
    const bool edition5 =
        test.edition.empty() || contains_word(test.edition, "5");
    return xml10 && version10 && edition5;
  }

  std::vector<conformance_test>
  select_tests(const std::vector<conformance_test>& tests) {
    std::vector<conformance_test> selected;
    std::copy_if(tests.begin(), tests.end(), std::back_inserter(selected),
                 is_selected);
    return selected;
  }

} // namespace xb::xmlconf_suite
