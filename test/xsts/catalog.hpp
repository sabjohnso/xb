#pragma once
/// @file
/// The catalog of the W3C XML Schema Test Suite (XSTS): the test sets that
/// suite.xml lists, and the test groups and tests of one test set.
///
/// The format is defined by common/xsts.xsd of the suite.  This module only
/// reads the metadata.  It does not open a schema document or an instance
/// document.
///
/// Laws (unit/catalog_test.cpp checks them):
///   - The result does not depend on the prefix of the namespace of the
///     suite.  A test set with the prefix "ts:" and the same test set in
///     the default namespace give equal values.
///   - Each document path is the href of the document, relative to `base`,
///     in its lexically normal form.
///   - Elements in other namespaces, and annotations, do not change the
///     result.
///   - A version attribute gives its tokens in their order, with any white
///     space between them.  An absent or empty attribute gives no tokens.
///   - A test group has at most one schema test (common/xsts.xsd).  A group
///     with two schemaTest elements throws std::runtime_error.
///
/// unit/catalog_test.cpp checks the first four laws with a property: a
/// random test set, written with a random prefix, random white space and
/// random foreign elements, reads back as the same value.

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xb::xsts {

  /// A list of version tokens, for example {"1.1"} or
  /// {"1.0", "full-xpath-in-CTA"}.
  using version_tokens = std::vector<std::string>;

  enum class test_kind { schema, instance };

  /// One expected element.  The suite gives the result for a processor
  /// that supports all of the tokens in `version`.
  struct expected_result {
    std::string
        validity; ///< As written: "valid", "invalid", "indeterminate"...
    version_tokens version;

    friend bool
    operator==(const expected_result&, const expected_result&) = default;
  };

  struct test_case {
    std::string name;
    test_kind kind = test_kind::schema;
    std::vector<std::filesystem::path> documents;
    std::vector<expected_result> expected;
    std::string status; ///< The status of the current element, or empty.
    version_tokens version;

    friend bool
    operator==(const test_case&, const test_case&) = default;
  };

  struct test_group {
    std::string name;
    version_tokens version;
    std::optional<test_case> schema_test;
    std::vector<test_case> instance_tests;

    friend bool
    operator==(const test_group&, const test_group&) = default;
  };

  struct test_set {
    std::string name;
    std::string contributor;
    version_tokens version;
    std::vector<test_group> groups;

    friend bool
    operator==(const test_set&, const test_set&) = default;
  };

  /// The test sets that the suite document `xml` refers to, relative to
  /// `base` (the directory of the suite document).
  /// @throws std::runtime_error for a document that is not well-formed.
  std::vector<std::filesystem::path>
  parse_suite(std::string_view xml, const std::filesystem::path& base);

  /// The test set document `xml`.  The paths of the documents are relative
  /// to `base` (the directory of the test set document).
  /// @throws std::runtime_error for a document that is not well-formed, and
  ///         for a test group with more than one schema test.
  test_set
  parse_test_set(std::string_view xml, const std::filesystem::path& base);

} // namespace xb::xsts
