#pragma once
#include <stdexcept>
#include <xb/rng_pattern.hpp>

namespace xb::rng {
  inline std::string
  position(const source_location& loc) {
    std::string result = loc.uri.empty() ? "" : loc.uri + ":";
    if (loc.line)
      result += std::to_string(loc.line) + ":" +
                std::to_string(loc.column + 1) + ": ";
    return result;
  }

  [[noreturn]] inline void
  invalid(const std::string& message, const source_location& loc = {}) {
    throw std::runtime_error("rng_schema: " + position(loc) + message);
  }

  // RELAX NG 4.17. One uncombined component is permitted, in any position.
  inline void
  add_start(grammar_pattern& g, std::unique_ptr<pattern> body,
            start_combination next) {
    if (!g.start) {
      g.start = std::move(body);
      g.combination = next;
    } else {
      auto& previous = g.combination;
      if (previous.plain && next.plain)
        invalid("duplicate start without combine", body->location);
      if (previous.method == combine_method::none)
        previous.method = next.method;
      if (next.method != combine_method::none && previous.method != next.method)
        invalid("conflicting start combine", body->location);
      previous.plain |= next.plain;
      if (previous.method == combine_method::choice)
        g.start =
            make_pattern(choice_pattern{std::move(g.start), std::move(body)});
      else
        g.start = make_pattern(
            interleave_pattern{std::move(g.start), std::move(body)});
    }
  }

  std::string
  resolve_href(const std::string& base, const std::string& href);
  void
  check_local(const pattern& p);
  void
  check_restrictions(const grammar_pattern& g);
} // namespace xb::rng
