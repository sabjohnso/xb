#include "suite/expectations.hpp"

#include <algorithm>
#include <stdexcept>

namespace xb::suite {

  namespace {

    // The length of the longest prefix of text, at most limit bytes, that
    // does not end inside a UTF-8 character: a continuation byte
    // (10xxxxxx) cannot start the rest.
    std::size_t
    utf8_prefix_length(std::string_view text, std::size_t limit) {
      std::size_t length = std::min(text.size(), limit);
      while (length > 0 && length < text.size() &&
             (static_cast<unsigned char>(text[length]) & 0xC0U) == 0x80U)
        --length;
      return length;
    }

    // A reason that a person wrote stays; an untriaged one gets the
    // detail of the current result.
    std::string
    reason_for(const test_result& result, const expectations& previous) {
      const auto old = previous.find(result.id);
      if (old != previous.end() && !is_untriaged(old->second.reason)) {
        return old->second.reason;
      } else {
        return untriaged_reason_of(result.detail);
      }
    }

    [[noreturn]] void
    bad_line(std::size_t number, const std::string& problem) {
      throw std::invalid_argument("expectations file, line " +
                                  std::to_string(number) + ": " + problem);
    }

    std::vector<std::string>
    split_tabs(std::string_view line) {
      std::vector<std::string> fields;
      std::size_t start = 0;
      for (auto tab = line.find('\t'); tab != std::string_view::npos;
           tab = line.find('\t', start)) {
        fields.emplace_back(line.substr(start, tab - start));
        start = tab + 1;
      }
      fields.emplace_back(line.substr(start));
      return fields;
    }

    // fields holds the id, the verdict and the reason.
    known_failure
    failure_of(const std::vector<std::string>& fields, std::size_t number) {
      const auto actual = verdict_from_string(fields[1]);
      if (actual) {
        return known_failure{*actual, fields[2]};
      } else {
        bad_line(number, "unknown verdict \"" + fields[1] + '"');
      }
    }

    void
    add_entry(std::string_view line, std::size_t number,
              expectations& entries) {
      const auto fields = split_tabs(line);
      if (fields.size() == 3 && !fields[0].empty() &&
          entries.count(fields[0]) == 0) {
        entries.emplace(fields[0], failure_of(fields, number));
      } else if (fields.size() != 3) {
        bad_line(number, "a line must have three fields with tabs between");
      } else if (fields[0].empty()) {
        bad_line(number, "the id is empty");
      } else {
        bad_line(number, "the id \"" + fields[0] + "\" is given two times");
      }
    }

    // The line without its line end ("\n" or "\r\n").
    std::string_view
    without_carriage_return(std::string_view line) {
      return !line.empty() && line.back() == '\r'
                 ? line.substr(0, line.size() - 1)
                 : line;
    }

    bool
    is_valid_reason(const std::string& reason) {
      return reason.find_first_of("\t\n\r") == std::string::npos;
    }

    bool
    is_valid_id(const std::string& id) {
      return !id.empty() && id.front() != '#' && is_valid_reason(id);
    }

    std::string
    format_entry(const std::string& id, const known_failure& failure) {
      if (is_valid_id(id) && is_valid_reason(failure.reason)) {
        return id + '\t' + std::string(to_string(failure.actual)) + '\t' +
               failure.reason + '\n';
      } else {
        throw std::invalid_argument("the expectations file cannot hold the "
                                    "entry \"" +
                                    id + "\"");
      }
    }

  } // namespace

  expectations
  parse_expectations(std::string_view text) {
    expectations entries;
    std::size_t number = 0;
    while (!text.empty()) {
      ++number;
      const auto end = text.find('\n');
      const auto line = without_carriage_return(text.substr(0, end));
      if (!line.empty() && line.front() != '#')
        add_entry(line, number, entries);
      text = end == std::string_view::npos ? std::string_view{}
                                           : text.substr(end + 1);
    }
    return entries;
  }

  std::string
  format_expectations(const expectations& entries, std::string_view header) {
    std::string text(header);
    for (const auto& [id, failure] : entries)
      text += format_entry(id, failure);
    return text;
  }

  expectations
  expectations_from(const std::vector<test_result>& results,
                    const expectations& previous) {
    expectations entries;
    for (const auto& result : results) {
      if (!result.passed()) {
        entries[result.id] =
            known_failure{result.actual, reason_for(result, previous)};
      }
    }
    return entries;
  }

  std::string
  untriaged_reason_of(std::string_view detail) {
    std::string first_line(detail.substr(0, detail.find_first_of("\r\n")));
    std::replace(first_line.begin(), first_line.end(), '\t', ' ');
    first_line.resize(utf8_prefix_length(first_line, max_detail_in_reason));
    if (first_line.empty()) {
      return std::string(untriaged_reason);
    } else {
      return std::string(untriaged_reason) + ": " + first_line;
    }
  }

  bool
  is_untriaged(std::string_view reason) {
    const std::string with_detail = std::string(untriaged_reason) + ": ";
    return reason == untriaged_reason ||
           reason.substr(0, with_detail.size()) == with_detail;
  }

} // namespace xb::suite
