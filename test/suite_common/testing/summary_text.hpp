#pragma once
/// @file
/// Reads the numbers of the lines of a report, so that a property can compare
/// a summary with the counts that it must show.

#include <cctype>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

namespace xb::suite::testing {

  /// The whole numbers in one line of text, in order.
  inline std::vector<std::size_t>
  numbers_in(const std::string& line) {
    std::vector<std::size_t> numbers;
    for (std::size_t at = 0; at < line.size();) {
      if (std::isdigit(static_cast<unsigned char>(line[at])) != 0) {
        std::size_t end = at;
        while (end < line.size() &&
               std::isdigit(static_cast<unsigned char>(line[end])) != 0)
          ++end;
        numbers.push_back(std::stoul(line.substr(at, end - at)));
        at = end;
      } else {
        ++at;
      }
    }
    return numbers;
  }

  /// The lines of a text, each one without its line feed.
  inline std::vector<std::string>
  lines_of(const std::string& text) {
    std::istringstream in(text);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);)
      lines.push_back(line);
    return lines;
  }

} // namespace xb::suite::testing
