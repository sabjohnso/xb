#pragma once
/// @file
/// Loads the XSD files of an integration test into one schema_set.
///
/// load_schema_set() reads each root file and, in each file, the schemas
/// that its include and import elements name.  An import whose location is
/// not a file on disk (for example a URL) is skipped.  A file is read one
/// time.

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>
#include <xb/schema_set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

/// Turns the value of a macro (a bare path from CMake) into a string.
#define XB_TEST_STRINGIFY_VALUE(x) #x
#define XB_TEST_STRINGIFY(x) XB_TEST_STRINGIFY_VALUE(x)

namespace xb::integration {

  inline std::string
  read_text_file(const std::filesystem::path& path) {
    std::ifstream file(path);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file),
            std::istreambuf_iterator<char>()};
  }

  namespace detail {

    inline void
    add_with_dependencies(const std::filesystem::path& path, schema_set& set,
                          std::set<std::filesystem::path>& parsed) {
      namespace fs = std::filesystem;
      const auto canonical = fs::canonical(path);
      if (parsed.insert(canonical).second) {
        expat_reader reader(read_text_file(canonical));
        schema_parser parser;
        auto parsed_schema = parser.parse(reader);
        const auto dir = canonical.parent_path();
        for (const auto& inc : parsed_schema.includes())
          add_with_dependencies(dir / inc.schema_location, set, parsed);
        for (const auto& imp : parsed_schema.imports()) {
          const auto import_path = dir / imp.schema_location;
          if (!imp.schema_location.empty() && fs::exists(import_path))
            add_with_dependencies(import_path, set, parsed);
        }
        set.add(std::move(parsed_schema));
      }
    }

  } // namespace detail

  /// A resolved schema_set of the root files and of their dependencies.
  inline schema_set
  load_schema_set(const std::vector<std::filesystem::path>& roots) {
    schema_set set;
    std::set<std::filesystem::path> parsed;
    for (const auto& root : roots)
      detail::add_with_dependencies(root, set, parsed);
    set.resolve();
    return set;
  }

} // namespace xb::integration
