#pragma once

#include <xb/schema_error.hpp>

#include <cstddef>
#include <string>

namespace xb {

  /// Inclusive per-document maxima. Zero allows no units of that resource.
  struct parse_limits {
    std::size_t max_depth = 10000;           ///< Root depth is one.
    std::size_t max_input_bytes = 64u << 20; ///< 64 MiB before decoding.
    std::size_t max_events = 1000000; ///< Starts, ends and coalesced text runs.
    std::size_t max_text_bytes = 64u << 20; ///< 64 MiB of decoded UTF-8 text.
    /// 128 MiB of UTF-8 string payload, including text, expanded names
    /// (URI and local part per occurrence), attribute values and namespace
    /// prefixes and URIs. Excludes container overhead and parser scratch space.
    std::size_t max_retained_bytes = 128u << 20;
  };

  enum class parse_limit {
    none,
    input_bytes,
    depth,
    events,
    text_bytes,
    retained_bytes
  };

  struct parse_limit_error : schema_input_error {
    parse_limit limit;

    explicit parse_limit_error(parse_limit breached)
        : schema_input_error(std::string("XML resource limit exceeded: ") +
                             description(breached)),
          limit(breached) {}

  private:
    static const char*
    description(parse_limit breached) {
      switch (breached) {
        case parse_limit::input_bytes:
          return "max_input_bytes";
        case parse_limit::depth:
          return "max_depth (element nesting)";
        case parse_limit::events:
          return "max_events";
        case parse_limit::text_bytes:
          return "max_text_bytes";
        case parse_limit::retained_bytes:
          return "max_retained_bytes";
        case parse_limit::none:
          return "none";
      }
      return "unknown";
    }
  };

  /// One document's remaining allowances. The first failure is sticky so
  /// even callbacks delivered after a stop request cannot store more data.
  class parse_budget {
  public:
    explicit parse_budget(const parse_limits& limits) : remaining_(limits) {}

    parse_limit
    exceeded() const {
      return exceeded_;
    }

    bool
    input(std::size_t bytes) {
      return charge(remaining_.max_input_bytes, bytes,
                    parse_limit::input_bytes);
    }

    bool
    can_enter(std::size_t current_depth) {
      return check(current_depth < remaining_.max_depth, parse_limit::depth);
    }

    bool
    event() {
      return charge(remaining_.max_events, 1, parse_limit::events);
    }

    bool
    text(std::size_t bytes) {
      // Report the first byte that would fail, even when one callback
      // crosses both limits. Text wins a tie.
      if (bytes <= remaining_.max_text_bytes &&
          bytes <= remaining_.max_retained_bytes &&
          exceeded_ == parse_limit::none) {
        remaining_.max_text_bytes -= bytes;
        remaining_.max_retained_bytes -= bytes;
        return true;
      }
      return check(false,
                   remaining_.max_text_bytes <= remaining_.max_retained_bytes
                       ? parse_limit::text_bytes
                       : parse_limit::retained_bytes);
    }

    bool
    retain(std::size_t bytes) {
      return charge(remaining_.max_retained_bytes, bytes,
                    parse_limit::retained_bytes);
    }

  private:
    bool
    check(bool fits, parse_limit limit) {
      if (!fits && exceeded_ == parse_limit::none) exceeded_ = limit;
      return exceeded_ == parse_limit::none;
    }

    bool
    charge(std::size_t& remaining, std::size_t amount, parse_limit limit) {
      if (check(amount <= remaining, limit)) {
        remaining -= amount;
        return true;
      }
      return false;
    }

    parse_limits remaining_;
    parse_limit exceeded_ = parse_limit::none;
  };

} // namespace xb
