#pragma once
/// @file
/// The text that xb_xsts writes for a run.
///
/// Laws (unit/report_test.cpp checks them):
///   - format_summary gives one line
///     "<contributor>: <n> tests, <p> passed, <k> known failures, <s> skipped"
///     and, for each skip reason that occurs, in the order of the reason
///     text, one line "  skipped, <reason>: <count>".
///   - format_differences gives one line "<kind>: <id>: <detail>" for each
///     difference, in order.

#include "comparison.hpp"
#include "runner.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xb::xsts {

  std::string
  format_summary(std::string_view contributor, const run_report& report,
                 std::size_t known_failures);

  std::string
  format_differences(const std::vector<difference>& differences);

} // namespace xb::xsts
