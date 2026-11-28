#pragma once

// The IDs of a document and the references to them (internal header).
//
// The table only keeps and answers.  It reports nothing: define() returns an
// outcome, and unresolved() returns the references that have no ID.  The
// validator turns the outcomes into errors.
//
// Meaning.  The table has the set of the defined IDs, and a list of
// references with no ID at the time of the reference.  A forward reference
// waits in the list, and an ID that comes later resolves it.
//
// Laws (test/unit/validation_validator_test.cpp checks them):
//   - define(id) gives `added` for the first call with `id`, and `duplicate`
//     for each later call.
//   - unresolved() is the list of the distinct referenced words, in order of
//     first use, less the defined IDs.  Each entry has the line, the column
//     and the path that refer() got with the first use of its word.
//   - refer() makes the path of a call at most one time, and only when the
//     call has a word with no ID and no entry.  A word that repeats, inside a
//     value or between values, gives no new entry and no path.

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace xb::validation::detail {

  /// The result of define().
  enum class id_outcome { added, duplicate };

  /// A reference to an ID that no element has, with the place of the first
  /// reference.
  struct unresolved_reference {
    std::string id;
    std::size_t line = 0;
    std::size_t column = 0;
    std::string path;
  };

  class id_table {
  public:
    /// Enters an ID.
    id_outcome
    define(const std::string& id) {
      return ids_.insert(id).second ? id_outcome::added : id_outcome::duplicate;
    }

    /// Enters the references of one value.  `words` is a range of texts (one
    /// for an IDREF, the items for an IDREFS).  `make_path` gives the path
    /// of the value.  It is called at most one time.
    template <typename Words, typename MakePath>
    void
    refer(const Words& words, std::size_t line, std::size_t column,
          MakePath make_path) {
      std::optional<std::string> path;
      for (const std::string_view word : words) {
        if (!ids_.contains(word) && !pending_ids_.contains(word)) {
          if (!path) path = make_path();
          pending_ids_.emplace(word);
          references_.push_back(
              unresolved_reference{std::string(word), line, column, *path});
        }
      }
    }

    /// The references that have no ID, in order of first use.
    std::vector<unresolved_reference>
    unresolved() const {
      std::vector<unresolved_reference> missing;
      for (const auto& reference : references_) {
        if (!ids_.contains(reference.id)) missing.push_back(reference);
      }
      return missing;
    }

  private:
    // A set of texts that a std::string_view can look up with no copy.
    struct text_hash {
      using is_transparent = void;

      std::size_t
      operator()(std::string_view text) const {
        return std::hash<std::string_view>{}(text);
      }
    };

    using text_set =
        std::unordered_set<std::string, text_hash, std::equal_to<>>;

    text_set ids_;
    /// The IDs in references_, so that each missing ID has one entry.
    text_set pending_ids_;
    std::vector<unresolved_reference> references_;
  };

} // namespace xb::validation::detail
