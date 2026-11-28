#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xb {

  /// A map from strings to values that can undo its changes.
  ///
  /// The writer uses it to end the scope of the namespace bindings of an
  /// element.
  ///
  /// Laws.  Let m be a map and k = m.mark().
  ///   1. Rollback.  After any sequence of set() and erase() calls,
  ///      m.rollback(k) gives a map in which find() returns the same
  ///      results as at the time of mark() k.
  ///   2. Nesting.  A mark that was taken after k stays valid until a
  ///      rollback to a mark that is older than it.  A rollback to the older
  ///      mark undoes all changes after it.
  ///   3. Idempotence.  m.rollback(k) twice gives the same map as once.
  ///
  /// A test checks the laws against a simple reference: a copy of the whole
  /// map at each mark.
  template <typename Value>
  class undoable_map {
  public:
    const Value*
    find(const std::string& key) const {
      const auto it = map_.find(key);
      return it != map_.end() ? &it->second : nullptr;
    }

    void
    set(const std::string& key, Value value) {
      log_.emplace_back(key, copy_of(key));
      map_[key] = std::move(value);
    }

    void
    erase(const std::string& key) {
      log_.emplace_back(key, copy_of(key));
      map_.erase(key);
    }

    std::size_t
    mark() const {
      return log_.size();
    }

    void
    rollback(std::size_t mark) {
      while (log_.size() > mark) {
        auto& [key, previous] = log_.back();
        if (previous) {
          map_[key] = std::move(*previous);
        } else {
          map_.erase(key);
        }
        log_.pop_back();
      }
    }

  private:
    std::optional<Value>
    copy_of(const std::string& key) const {
      const Value* value = find(key);
      return value != nullptr ? std::optional<Value>(*value) : std::nullopt;
    }

    std::unordered_map<std::string, Value> map_;
    std::vector<std::pair<std::string, std::optional<Value>>> log_;
  };

} // namespace xb
