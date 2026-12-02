#pragma once
/// @file
/// Reads spectest.xml, the RELAX NG test suite of James Clark.
///
/// The file has nested testSuite elements.  A testCase has section elements,
/// then optional resource and dir elements (files for externalRef and
/// include), then either an incorrect element (a schema that a processor must
/// refuse) or a correct element (a schema that a processor must accept)
/// followed by valid and invalid elements (instance documents).
///
/// Laws (unit/spectest_test.cpp checks them):
///   - parse_spectest gives one test_case for each testCase element, in the
///     order of the document.  number counts from 1.
///   - schema, each resource text and each instance document is the text
///     between the start tag and the end tag of its element, without a
///     change, after the expansion of the entities that the internal DTD
///     subset of the file declares.
///   - The path of a resource is its name, with the names of the dir
///     elements around it before it, separated by '/'.
///   - section is the text of the first section element of the testCase.
///   - parse_spectest throws std::runtime_error for a text that is not well
///     formed, and for a testCase that has neither incorrect nor correct.
///   - schema_id, valid_id and invalid_id give
///     "<section>#case-<number>/<role>", where the role is "schema",
///     "valid-<i>" or "invalid-<i>" (i counts from 1).  The ids of one file
///     are different from each other.

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xb::relaxng_suite {

  struct resource_file {
    std::string path; ///< Relative to the directory of the schema.
    std::string text;

    friend bool
    operator==(const resource_file&, const resource_file&) = default;
  };

  struct test_case {
    std::size_t number = 0; ///< Position in the document, from 1.
    std::string section;
    bool schema_is_correct = false;
    std::string schema;
    std::vector<resource_file> resources;
    std::vector<std::string> valid;
    std::vector<std::string> invalid;
  };

  std::vector<test_case>
  parse_spectest(std::string_view xml);

  std::string
  schema_id(const test_case& test);

  /// `index` counts from 1.
  std::string
  valid_id(const test_case& test, std::size_t index);

  /// `index` counts from 1.
  std::string
  invalid_id(const test_case& test, std::size_t index);

} // namespace xb::relaxng_suite
