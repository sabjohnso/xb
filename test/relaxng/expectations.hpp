#pragma once
/// @file
/// The expectations file of the RELAX NG suite: the checks that xb is known
/// to fail.  The format, the comparison and the reasons are the code that
/// the three suite drivers share (suite/expectations.hpp,
/// suite/comparison.hpp).  This header gives the names to the namespace of
/// the suite, and the comment lines of its file.

#include "suite/comparison.hpp"
#include "suite/expectations.hpp"

#include <string_view>

namespace xb::relaxng_suite {

  using suite::compare;
  using suite::difference;
  using suite::difference_kind;
  using suite::expectations;
  using suite::expectations_from;
  using suite::known_failure;
  using suite::parse_expectations;

  inline constexpr std::string_view expectations_header =
      "# Checks of the RELAX NG test suite (spectest.xml) that xb fails.\n"
      "# Each line: <check id> TAB <verdict of xb> TAB <reason>.\n"
      "# xb_relaxng_suite --write-expectations writes this file.  Edit only\n"
      "# the reasons.\n";

  /// The comment lines of the file of the compact syntax run.
  inline constexpr std::string_view compact_expectations_header =
      "# Checks of the RELAX NG test suite (spectest.xml) that xb fails when\n"
      "# it writes each correct schema as RNC and reads the RNC again.\n"
      "# Each line: <check id> TAB <verdict of xb> TAB <reason>.\n"
      "# xb_relaxng_compact_suite --write-expectations writes this file.\n"
      "# Edit only the reasons.\n";

} // namespace xb::relaxng_suite
