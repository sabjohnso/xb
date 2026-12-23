#pragma once

#include <cstddef>
#include <span>
#include <stdexcept>

namespace xb::wire {

  // --- validation_level: compile-time validation policy --------------------
  //
  // Used as a non-type template parameter on buffer-backed types.
  // Ordered so that comparisons (>=, <) select the appropriate checks:
  //
  //   if constexpr (V >= validation_level::structural) { ... }
  //
  // Dead branches are eliminated by the language (if constexpr), not the
  // optimizer.

  enum class validation_level : int {
    discriminant = 0, // minimum: identify message type only
    structural = 1,   // type + cardinality checks
    full = 2,         // all XSD facets enforced
  };

  namespace detail {
    // Check the complete extent before constructing a view of any item.
    template <class Item, validation_level V>
    void
    check_counted_items(std::span<const std::byte> bytes, std::size_t count) {
      constexpr auto width = Item::wire_size;
      static_assert(width > 0, "counted items need a fixed nonzero size");
      if (count > bytes.size() / width)
        throw std::runtime_error("repeat count exceeds buffer");
      if constexpr (V == validation_level::full)
        for (std::size_t i = 0; i < count; ++i)
          (void)Item(bytes.subspan(i * width, width));
    }

    template <class Item, validation_level V>
    void
    check_remaining_items(std::span<const std::byte> bytes) {
      while (!bytes.empty()) {
        const auto width = Item::compute_size(bytes);
        if (!width || width > bytes.size())
          throw std::runtime_error("incomplete repeated item");
        if constexpr (V == validation_level::full)
          (void)Item(bytes.first(width));
        bytes = bytes.subspan(width);
      }
    }
  } // namespace detail

  // --- buffer type aliases -------------------------------------------------

  using const_buffer = std::span<const std::byte>;
  using mutable_buffer = std::span<std::byte>;

  // --- parse_result: frame parser outcome ----------------------------------

  enum class parse_result {
    ok,        ///< All layers parsed, all messages delivered.
    truncated, ///< Buffer too small for next layer or message.
    mismatch,  ///< Match condition failed (wrong protocol).
    empty,     ///< No messages (e.g., message_count == 0).
  };

  struct parse_error {
    parse_result result;
    unsigned layer_index;
    std::size_t byte_offset;
  };

} // namespace xb::wire
