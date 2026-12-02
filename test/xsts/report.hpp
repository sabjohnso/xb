#pragma once
/// @file
/// The text that xb_xsts writes for a run.  The lines for the differences
/// are the same in each suite driver (suite/comparison.hpp).
///
/// Laws (unit/report_test.cpp checks them):
///   - format_summary gives one line
///     "<contributor>: <n> tests, <p> passed, <k> known failures, <s> skipped"
///     and, for each skip reason that occurs, in the order of the reason
///     text, one line "  skipped, <reason>: <count>".

#include "runner.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace xb::xsts {

  std::string
  format_summary(std::string_view contributor, const run_report& report,
                 std::size_t known_failures);

} // namespace xb::xsts
