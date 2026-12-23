#pragma once
/// @file
/// The catalog of the W3C XML Conformance Test Suite (xmlconf.xml) and the
/// selection of its tests.
///
/// The catalog includes the test files of the contributors through external
/// entities, and xb's XML reader does not read external entities.  Thus
/// read_catalog reads the declarations "<!ENTITY name SYSTEM "file">" of the
/// DOCTYPE of the catalog, and puts the text of each file in the place of its
/// references "&name;" before it parses the catalog.  The XML declaration at
/// the start of an included file is not part of the text.
///
/// Laws (unit/catalog_test.cpp checks them):
///   - read_catalog gives the TEST elements in document order.  The file of
///     a test is its URI, relative to the directory of the catalog, with the
///     xml:base values of the TESTCASES elements around the TEST, nearest
///     last.  The part of a test is the first directory name of that file
///     relative to the directory of the catalog.
///   - OUTPUT and OUTPUT3 have the same base as URI, including xml:base
///     on TEST itself. An absent reference gives an empty path.
///   - The optional attributes RECOMMENDATION, EDITION, VERSION and NAMESPACE
///     are empty when the TEST does not have them.
///   - read_catalog throws std::runtime_error, with the path in what(), for a
///     file that it cannot read, and for a TEST with a type that it does not
///     know.
///   - select_tests keeps, in order, the tests that are for XML 1.0, for
///     edition 5 of it, and the tests of Namespaces in XML 1.0: the
///     RECOMMENDATION is absent or starts with "XML1.0" or "NS1.0" (the
///     recommendation and its errata); the VERSION is absent or names 1.0;
///     the EDITION is absent or names 5.  A test with NAMESPACE="no" is
///     kept: the runner expects that xb refuses the document.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace xb::xmlconf_suite {

  enum class test_type { valid, invalid, not_wf, error };

  constexpr std::string_view
  to_string(test_type type) {
    if (type == test_type::valid) {
      return "valid";
    } else if (type == test_type::invalid) {
      return "invalid";
    } else if (type == test_type::not_wf) {
      return "not-wf";
    } else {
      return "error";
    }
  }

  struct conformance_test {
    std::string id;
    test_type type = test_type::valid;
    std::filesystem::path document;
    std::string part;
    std::string recommendation;
    std::string edition;
    std::string version;
    std::string namespaces; ///< The attribute NAMESPACE.
    std::filesystem::path output = {};
    std::filesystem::path output3 = {};
  };

  std::vector<conformance_test>
  read_catalog(const std::filesystem::path& catalog_file);

  bool
  is_selected(const conformance_test& test);

  std::vector<conformance_test>
  select_tests(const std::vector<conformance_test>& tests);

} // namespace xb::xmlconf_suite
