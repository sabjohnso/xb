#include "doctype.hpp"

namespace xb::xmlconf_suite {

  namespace {

    constexpr std::size_t npos = std::string_view::npos;

    bool
    is_space(char c) {
      return c == ' ' || c == '\t' || c == '\n' || c == '\r';
    }

    bool
    starts_with_at(std::string_view text, std::size_t at,
                   std::string_view prefix) {
      return text.compare(at, prefix.size(), prefix) == 0;
    }

    std::size_t
    skip_spaces(std::string_view text, std::size_t at) {
      while (at < text.size() && is_space(text[at]))
        ++at;
      return at;
    }

    // The offset after the first `terminator` at or after `from`, or npos.
    std::size_t
    after(std::string_view text, std::size_t from,
          std::string_view terminator) {
      const auto found = text.find(terminator, from);
      return found == npos ? npos : found + terminator.size();
    }

    bool
    has_utf16_byte_order_mark(std::string_view document) {
      return starts_with_at(document, 0, "\xFF\xFE") ||
             starts_with_at(document, 0, "\xFE\xFF");
    }

    std::size_t
    skip_utf8_byte_order_mark(std::string_view document) {
      return starts_with_at(document, 0, "\xEF\xBB\xBF") ? 3 : 0;
    }

    // A quoted string that starts at `at`.  Gives its text and the offset
    // after the closing quote.
    struct quoted {
      std::string text;
      std::size_t next = npos;
    };

    std::optional<quoted>
    read_quoted(std::string_view text, std::size_t at) {
      if (at < text.size() && (text[at] == '"' || text[at] == '\'')) {
        const auto close = text.find(text[at], at + 1);
        if (close != npos) {
          return quoted{std::string(text.substr(at + 1, close - at - 1)),
                        close + 1};
        }
      }
      return std::nullopt;
    }

    // The end of the internal subset: the offset of its closing "]", or npos.
    std::size_t
    find_subset_end(std::string_view text, std::size_t from) {
      std::size_t at = from;
      while (at < text.size()) {
        const char c = text[at];
        if (c == ']') {
          return at;
        } else if (c == '"' || c == '\'') {
          const auto close = text.find(c, at + 1);
          if (close == npos) return npos;
          at = close + 1;
        } else if (starts_with_at(text, at, "<!--")) {
          at = after(text, at + 4, "-->");
          if (at == npos) return npos;
        } else if (starts_with_at(text, at, "<?")) {
          at = after(text, at + 2, "?>");
          if (at == npos) return npos;
        } else {
          ++at;
        }
      }
      return npos;
    }

    struct identifiers {
      std::optional<std::string> public_id;
      std::optional<std::string> system_id;
      std::size_t next = npos;
    };

    // The external identifier after the name: nothing, SYSTEM "s", or
    // PUBLIC "p" "s".  `next` is npos when the text is not valid.
    identifiers
    read_identifiers(std::string_view text, std::size_t at) {
      identifiers ids;
      ids.next = at;
      const bool system = starts_with_at(text, at, "SYSTEM");
      const bool pub = starts_with_at(text, at, "PUBLIC");
      if (system || pub) {
        auto first = read_quoted(text, skip_spaces(text, at + 6));
        auto second = first && pub
                          ? read_quoted(text, skip_spaces(text, first->next))
                          : first;
        if (second) {
          if (pub) ids.public_id = first->text;
          ids.system_id = second->text;
          ids.next = second->next;
        } else {
          ids.next = npos;
        }
      }
      return ids;
    }

    // Reads the DOCTYPE that starts at `begin`.
    std::optional<doctype>
    read_doctype(std::string_view text, std::size_t begin) {
      constexpr std::string_view keyword = "<!DOCTYPE";
      const auto name_start = skip_spaces(text, begin + keyword.size());
      auto name_end = name_start;
      while (name_end < text.size() && !is_space(text[name_end]) &&
             text[name_end] != '[' && text[name_end] != '>')
        ++name_end;
      const auto ids = read_identifiers(text, skip_spaces(text, name_end));
      if (ids.next == npos) return std::nullopt;
      doctype found;
      found.root = std::string(text.substr(name_start, name_end - name_start));
      found.public_id = ids.public_id;
      found.system_id = ids.system_id;
      found.begin = begin;
      auto at = skip_spaces(text, ids.next);
      if (at < text.size() && text[at] == '[') {
        const auto subset_end = find_subset_end(text, at + 1);
        if (subset_end == npos) return std::nullopt;
        found.internal_subset =
            std::string(text.substr(at + 1, subset_end - at - 1));
        at = skip_spaces(text, subset_end + 1);
      }
      if (at < text.size() && text[at] == '>') {
        found.end = at + 1;
        return found;
      } else {
        return std::nullopt;
      }
    }

    // The external subset without its byte order mark and its text
    // declaration.
    std::string_view
    without_text_declaration(std::string_view subset) {
      subset.remove_prefix(skip_utf8_byte_order_mark(subset));
      const bool declaration = starts_with_at(subset, 0, "<?xml") &&
                               subset.size() > 5 && is_space(subset[5]);
      if (declaration) {
        const auto end = after(subset, 5, "?>");
        return end == npos ? subset : subset.substr(end);
      } else {
        return subset;
      }
    }

  } // namespace

  std::optional<doctype>
  find_doctype(std::string_view document) {
    if (has_utf16_byte_order_mark(document)) return std::nullopt;
    std::size_t at = skip_utf8_byte_order_mark(document);
    while (at != npos) {
      at = skip_spaces(document, at);
      if (starts_with_at(document, at, "<?")) {
        at = after(document, at + 2, "?>");
      } else if (starts_with_at(document, at, "<!--")) {
        at = after(document, at + 4, "-->");
      } else if (starts_with_at(document, at, "<!DOCTYPE")) {
        return read_doctype(document, at);
      } else {
        return std::nullopt;
      }
    }
    return std::nullopt;
  }

  std::string
  merged_subset(const doctype& found, std::string_view external_subset) {
    return found.internal_subset + "\n" +
           std::string(without_text_declaration(external_subset));
  }

  std::string
  merge_external_subset(std::string_view document, const doctype& found,
                        std::string_view external_subset) {
    std::string merged(document.substr(0, found.begin));
    merged += "<!DOCTYPE " + found.root + " [";
    merged += merged_subset(found, external_subset);
    merged += "]>";
    merged += document.substr(found.end);
    return merged;
  }

} // namespace xb::xmlconf_suite
