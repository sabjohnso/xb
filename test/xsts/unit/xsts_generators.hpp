#pragma once
/// @file
/// RapidCheck generators for the property tests of the XSTS driver.

#include "expectations.hpp"
#include "runner.hpp"
#include "verdict.hpp"

#include <rapidcheck.h>

#include <cstddef>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace xb::xsts::testing {

  /// The elements of `items` in a random order (a Fisher-Yates shuffle).
  /// Call it only inside a property: it draws values.
  template <typename T>
  std::vector<T>
  shuffled(std::vector<T> items) {
    for (std::size_t i = items.size(); i > 1; --i) {
      const auto j = *rc::gen::inRange<std::size_t>(0, i);
      std::swap(items[i - 1], items[j]);
    }
    return items;
  }

  inline rc::Gen<verdict>
  gen_verdict() {
    return rc::gen::element(verdict::valid, verdict::invalid,
                            verdict::not_checked);
  }

  inline rc::Gen<verdict>
  gen_suite_verdict() {
    return rc::gen::element(verdict::valid, verdict::invalid);
  }

  /// Text of 1 to 4 pieces from a small alphabet.  Many texts are prefixes
  /// of other texts, and the pieces include a space, '#', '/' and a
  /// character that is not ASCII.
  inline rc::Gen<std::string>
  gen_text() {
    return rc::gen::exec([] {
      const auto count = *rc::gen::inRange(1, 5);
      std::string text;
      for (int i = 0; i < count; ++i)
        text +=
            *rc::gen::element<std::string>("a", "b", " ", "#", "/", "\xc3\xa9");
      return text;
    });
  }

  /// A valid id of the expectations file (expectations.hpp).
  inline rc::Gen<std::string>
  gen_id() {
    return rc::gen::suchThat(
        gen_text(), [](const std::string& s) { return s.front() != '#'; });
  }

  /// A valid reason of the expectations file: it can be empty.
  inline rc::Gen<std::string>
  gen_reason() {
    return rc::gen::oneOf(rc::gen::just(std::string()), gen_text());
  }

  inline rc::Gen<expectations>
  gen_expectations() {
    return rc::gen::container<expectations>(
        gen_id(),
        rc::gen::construct<known_failure>(gen_verdict(), gen_reason()));
  }

  /// Results with unique ids, some with a detail.
  inline rc::Gen<std::vector<test_result>>
  gen_results() {
    return rc::gen::exec([] {
      const auto ids = *rc::gen::container<std::set<std::string>>(gen_id());
      std::vector<test_result> results;
      for (const auto& id : ids) {
        test_result r;
        r.id = id;
        r.expected = *gen_suite_verdict();
        r.actual = *gen_verdict();
        r.detail = *rc::gen::element<std::string>("", "why");
        results.push_back(r);
      }
      return results;
    });
  }

  /// Results, and expectations whose ids overlap the ids of the results.
  inline rc::Gen<expectations>
  gen_expectations_for(const std::vector<test_result>& results) {
    return rc::gen::exec([results] {
      auto entries = *gen_expectations();
      for (const auto& r : results)
        if (*rc::gen::arbitrary<bool>())
          entries[r.id] = known_failure{*gen_verdict(), *gen_reason()};
      return entries;
    });
  }

} // namespace xb::xsts::testing
