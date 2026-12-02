#pragma once
/// @file
/// The expectations file: the tests that xb is known to fail, with the
/// verdict that xb gives and a reason.  The three suite drivers (XSTS,
/// RELAX NG, XML conformance) share it.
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
///   - parse_expectations(format_expectations(e, h)) == e for each e with
///     valid ids and reasons and each header h, also without the last line
///     feed, and also with CRLF line ends.
///   - format_expectations throws std::invalid_argument for an entry with
///     an id or a reason that is not valid.
///   - format_expectations writes the header, then the entries in the order
///     of their ids.  Thus format_expectations(expectations_from(r, p), h)
///     does not depend on the order of the results r.
///   - parse_expectations throws std::invalid_argument, with the number of
///     the line (comments and empty lines count), for a line without three
///     fields, for an empty id, for an unknown verdict, and for an id that
///     an earlier line gives.
///   - expectations_from(results, previous) has an entry exactly for each
///     result that did not pass, with the verdict of the result.  It keeps
///     the reason of the previous entry for the same id when a person wrote
///     it (the reason is not untriaged).  Otherwise the reason is
///     untriaged_reason_of(the detail of the result).
///   - untriaged_reason_of(detail) is "untriaged" for an empty detail, else
///     "untriaged: " and the first line of the detail, with each tab as a
///     space, and at most max_detail_in_reason bytes of it, cut before a
///     UTF-8 character and not inside it.  The result is always a valid
///     reason, and is_untriaged gives true for it.
///   - is_untriaged(reason) is true exactly for "untriaged" and for a
///     reason that starts with "untriaged: ".  Any other reason is from a
///     person, for example "untriaged-by-design".
///   - expectations_from(r, expectations_from(r, p)) ==
///     expectations_from(r, p): to write the file again does not change it.
///   - expectations_from gives the same entries for a vector of a type that
///     derives from test_result as for the vector of the base parts.

#include "suite/result.hpp"
#include "suite/verdict.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace xb::suite {

  struct known_failure {
    verdict actual = verdict::not_checked;
    std::string reason;

    friend bool
    operator==(const known_failure&, const known_failure&) = default;
  };

  /// The known failures, by test id.
  using expectations = std::map<std::string, known_failure>;

  inline constexpr std::string_view untriaged_reason = "untriaged";
  inline constexpr std::size_t max_detail_in_reason = 200;

  std::string
  untriaged_reason_of(std::string_view detail);

  bool
  is_untriaged(std::string_view reason);

  expectations
  parse_expectations(std::string_view text);

  /// The text of the file: `header` (comment lines, each with its line
  /// feed), then the entries.
  std::string
  format_expectations(const expectations& entries, std::string_view header);

  expectations
  expectations_from(const std::vector<test_result>& results,
                    const expectations& previous);

  template <derived_result R>
  expectations
  expectations_from(const std::vector<R>& results,
                    const expectations& previous) {
    return expectations_from(plain_results(results), previous);
  }

} // namespace xb::suite
