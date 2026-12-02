#pragma once
/// @file
/// The expectations file of one part of the XML conformance suite: the tests
/// that xb is known to fail.  The format, the comparison and the reasons are
/// the code that the three suite drivers share (suite/expectations.hpp,
/// suite/comparison.hpp).  This header gives the names to the namespace of
/// the suite, and the comment lines of its file.

#include "suite/comparison.hpp"
#include "suite/expectations.hpp"

#include <string_view>

namespace xb::xmlconf_suite {

  using suite::compare;
  using suite::difference;
  using suite::difference_kind;
  using suite::expectations;
  using suite::expectations_from;
  using suite::known_failure;
  using suite::parse_expectations;

  inline constexpr std::string_view expectations_header =
      "# Tests of the W3C XML Conformance Test Suite that xb fails.\n"
      "# Each line: <test id> TAB <verdict of xb> TAB <reason>.\n"
      "# xb_xmlconf_suite --write-expectations writes this file.  Edit only\n"
      "# the reasons.\n";

} // namespace xb::xmlconf_suite
