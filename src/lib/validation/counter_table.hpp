#pragma once

// A count for each key (internal header).  The validator counts the children
// of an element by name, to give each child its position among the siblings
// with the same name.
//
// The simple reference is a map from the key to the count.  This table is the
// same, but it keeps the first keys in a small vector, so that the usual
// element (few different children) costs no allocation.  Only an element
// with more different keys than `small_limit` allocates a hash table, so a
// parent with many different children costs O(1) for each child.
//
// Laws (test/unit/validation_validator_test.cpp checks them):
//   - bump(k) gives the number of calls of bump(k) since the last clear().
//   - clear() forgets all counts and gives the memory of the hash table
//     back: the table then counts as a new table.  One table serves many
//     parents in turn.
//   - The laws hold for any number of different keys.  The representation
//     (the vector and the hash table) is not part of the interface.

#include <algorithm>
#include <cstddef>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xb::validation::detail {

  template <typename Key>
  class counter_table {
  public:
    /// Forgets all counts.  Gives the memory of a hash table back.
    void
    clear() {
      small_.clear();
      large_.reset();
    }

    /// Adds 1 to the count of `key`, and gives the new count.
    std::size_t
    bump(const Key& key) {
      const auto found =
          std::find_if(small_.begin(), small_.end(),
                       [&](const auto& entry) { return entry.first == key; });
      if (found != small_.end()) {
        return ++found->second;
      } else if (large_ == nullptr && small_.size() < small_limit) {
        small_.emplace_back(key, 1);
        return 1;
      } else {
        return ++overflow()[key];
      }
    }

  private:
    /// The most keys that the vector holds.
    static constexpr std::size_t small_limit = 16;

    std::unordered_map<Key, std::size_t>&
    overflow() {
      if (large_ == nullptr) {
        large_ = std::make_unique<std::unordered_map<Key, std::size_t>>();
      }
      return *large_;
    }

    std::vector<std::pair<Key, std::size_t>> small_;
    std::unique_ptr<std::unordered_map<Key, std::size_t>> large_;
  };

} // namespace xb::validation::detail
