#pragma once
/// @file
/// The expectations file: the tests that xb is known to fail, with the
/// verdict that xb gives and a reason category.
///
/// The file has one entry on each line: "<id>\t<verdict>\t<reason>".  A line
/// that starts with '#' is a comment.  An empty line has no effect.  A
/// carriage return at the end of a line is ignored, so a file with CRLF
/// line ends reads the same.
///
/// A valid id is not empty, does not start with '#', and has no tab, line
/// feed or carriage return.  A valid reason has no tab, line feed or
/// carriage return.
///
/// Laws (unit/expectations_test.cpp checks them):
///   - parse_expectations(format_expectations(e)) == e for each e with valid
///     ids and reasons, also without the last line feed.
///   - format_expectations throws std::invalid_argument for an entry with
///     an id or a reason that is not valid.
///   - format_expectations writes the entries in the order of their ids.
///     Thus format_expectations(expectations_from(r, p)) does not depend
///     on the order of the results r.
///   - parse_expectations throws std::invalid_argument, with the number of
///     the line (comments and empty lines count), for a line without three
///     fields, for an empty id, for an unknown verdict, and for an id that
///     an earlier line gives.
///   - expectations_from(results, previous) has an entry exactly for each
///     result that did not pass, with the verdict of the result.  It keeps
///     the reason of the previous entry for the same id.  A new entry gets
///     the reason "untriaged".
///   - expectations_from(r, expectations_from(r, p)) ==
///     expectations_from(r, p): to write the file again does not change it.

#include "runner.hpp"
#include "verdict.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace xb::xsts {

  struct known_failure {
    verdict actual = verdict::not_checked;
    std::string reason;

    friend bool
    operator==(const known_failure&, const known_failure&) = default;
  };

  /// The known failures, by test id.
  using expectations = std::map<std::string, known_failure>;

  inline constexpr std::string_view untriaged_reason = "untriaged";

  expectations
  parse_expectations(std::string_view text);

  std::string
  format_expectations(const expectations& entries);

  expectations
  expectations_from(const std::vector<test_result>& results,
                    const expectations& previous);

} // namespace xb::xsts
