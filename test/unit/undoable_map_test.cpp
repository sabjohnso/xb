// Tests for the laws of undoable_map (see the header).
//
// The reference is the simplest map that can undo: a plain map, and a copy
// of the whole map at each mark.  A random sequence of set, erase, mark and
// rollback calls goes to both, and find() must agree on each key after each
// step.

#include "../../src/lib/undoable_map.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

  using reference_map = std::map<std::string, int>;

  const std::vector<std::string> keys = {"a", "b", "c", "d"};

  enum class action { set, erase, mark, rollback };

  struct step {
    action what;
    std::string key;
    int value;
    std::size_t which; // the index of the mark for a rollback, modulo the count
  };

  rc::Gen<step>
  gen_step() {
    return rc::gen::exec([] {
      step s;
      s.what = *rc::gen::element(action::set, action::set, action::erase,
                                 action::mark, action::rollback);
      s.key = *rc::gen::elementOf(keys);
      s.value = *rc::gen::inRange(0, 3);
      s.which = *rc::gen::inRange<std::size_t>(0, 8);
      return s;
    });
  }

  // The state of a test: the map under test, the reference, and the marks
  // that are still valid, oldest first.
  struct state {
    xb::undoable_map<int> map;
    reference_map reference;
    std::vector<std::pair<std::size_t, reference_map>> marks;
  };

  void
  apply(state& s, const step& step) {
    switch (step.what) {
      case action::set:
        s.map.set(step.key, step.value);
        s.reference[step.key] = step.value;
        break;
      case action::erase:
        s.map.erase(step.key);
        s.reference.erase(step.key);
        break;
      case action::mark:
        s.marks.emplace_back(s.map.mark(), s.reference);
        break;
      case action::rollback:
        if (!s.marks.empty()) {
          const auto index = step.which % s.marks.size();
          s.map.rollback(s.marks[index].first);
          s.reference = s.marks[index].second;
          s.marks.resize(index + 1);
        }
        break;
    }
  }

  bool
  agrees(const state& s) {
    for (const auto& key : keys) {
      const int* found = s.map.find(key);
      const auto expected = s.reference.find(key);
      if (expected == s.reference.end()
              ? found != nullptr
              : found == nullptr || *found != expected->second)
        return false;
    }
    return true;
  }

} // namespace

TEST_CASE("undoable_map: rollback restores the state at the mark",
          "[undoable_map]") {
  xb::undoable_map<int> map;
  map.set("a", 1);
  const auto mark = map.mark();
  map.set("a", 2);
  map.set("b", 3);
  map.erase("a");
  map.rollback(mark);
  REQUIRE(map.find("a") != nullptr);
  CHECK(*map.find("a") == 1);
  CHECK(map.find("b") == nullptr);
}

TEST_CASE("undoable_map law: it agrees with a copy of the map at each mark",
          "[undoable_map][property]") {
  CHECK(rc::check([] {
    const auto steps = *rc::gen::container<std::vector<step>>(gen_step());
    state s;
    for (const auto& step : steps) {
      apply(s, step);
      RC_ASSERT(agrees(s));
    }
  }));
}

// Cost law.  The work of the map is linear: each set() and each erase() copies
// at most one value, and mark() and rollback() copy none.  The work does not
// depend on the number of keys in the map.  The test counts copies of a
// value type, so it does not depend on a clock.  The reference is the cost
// of the simplest map that can undo (a copy of the whole map at each mark),
// which copies each value at each mark.
namespace {

  struct counted {
    static inline std::size_t copies = 0;

    int value = 0;

    counted() = default;

    explicit counted(int v) : value(v) {}

    counted(const counted& other) : value(other.value) { ++copies; }

    counted(counted&&) noexcept = default;

    counted&
    operator=(const counted& other) {
      value = other.value;
      ++copies;
      return *this;
    }

    counted&
    operator=(counted&&) noexcept = default;
  };

  // Sets count keys with a mark after each one, sets each key again, and
  // rolls back to the first mark.  Returns the number of copies and the
  // number of set() calls that replace a value (the only calls that need a
  // copy).
  std::pair<std::size_t, std::size_t>
  nested_scopes(int count) {
    counted::copies = 0;
    xb::undoable_map<counted> map;
    const auto first = map.mark();
    for (int i = 0; i < count; ++i) {
      map.set("k" + std::to_string(i), counted(i));
      map.mark();
    }
    for (int i = 0; i < count; ++i)
      map.set("k" + std::to_string(i), counted(i + 1));
    map.rollback(first);
    return {counted::copies, static_cast<std::size_t>(count)};
  }

} // namespace

TEST_CASE("undoable_map cost law: a change copies at most one value",
          "[undoable_map]") {
  for (const int count : {10, 200, 2000}) {
    const auto [copies, replacing_sets] = nested_scopes(count);
    INFO("keys: " << count << ", copies: " << copies
                  << ", replacing set calls: " << replacing_sets);
    CHECK(copies <= replacing_sets);
  }
}

TEST_CASE("undoable_map law: a rollback to the same mark twice changes "
          "nothing",
          "[undoable_map][property]") {
  CHECK(rc::check([] {
    const auto steps = *rc::gen::container<std::vector<step>>(gen_step());
    state s;
    for (const auto& step : steps)
      apply(s, step);
    if (!s.marks.empty()) {
      s.map.rollback(s.marks.front().first);
      s.map.rollback(s.marks.front().first);
      s.reference = s.marks.front().second;
      RC_ASSERT(agrees(s));
    }
  }));
}
