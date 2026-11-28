// Tests for xb::validation::content_model.
//
// The example tests state the meaning of each constructor.  The property
// tests state the laws of the algebra.  Each law compares the derivative
// matcher with ref_matches(), a backtracking matcher that follows the
// meaning of each constructor directly (see the file comment of
// content_model.hpp).  ref_matches() is the specification.  It is slow, so
// it stays in the tests, and the words that it sees are short.
//
// Laws that this file checks, besides the ones that content_model.hpp lists
// (the file has a RapidCheck property for each, inside Catch2):
//   - first_match(m, x) is the front of first_matches(m, x), or no value when
//     that list is empty.
//   - A repeat of a repeat never wraps a product of counts.  For counts up to
//     the largest std::size_t, a 128-bit reference decides if the nested
//     repeat is one repeat, and which small words it accepts.
//   - The size of a model saturates at the largest std::size_t, and
//     size(sequence(x, y)) == size(x) + size(y) + 1 when no part simplifies.
//   - choice_of() makes a set, also with more than eight alternatives (the
//     indexed set), with duplicates, in any order, and with leaves that have
//     one hash.
//   - A cap refuses exactly the derivatives above it, after 0 to k children.
//   - The derivative of (a{n1,m1}){n2,m2} has at most one alternative for
//     each counter state.
//
// The RC_CLASSIFY lines of each property print how often the generator
// reaches each case.

#include <xb/validation/content_model.hpp>
#include <xb/validation/name_test.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using xb::occurrence;
using xb::qname;
using xb::unbounded;
using xb::validation::content_model;
using xb::validation::first_match;
using xb::validation::first_matches;
using xb::validation::name_test;

namespace {

  // Each property runs 300 cases unless RC_PARAMS in the environment says
  // otherwise.  RapidCheck reads RC_PARAMS at its first check, which comes
  // after this initialiser.
  [[maybe_unused]] const bool rapidcheck_defaults_set = [] {
    ::setenv("RC_PARAMS", "max_success=300", /*overwrite=*/0);
    return true;
  }();

  // -- Words: sequences of element names --------------------------------
  //
  // A lower-case letter a, b or c is a name in no namespace.  An upper-case
  // letter is the same local name in the namespace "urn:n", so that some
  // near misses differ only in the namespace.  The letter x is the local
  // name "a" in the namespace "urn:o", which the wildcards list.  The letter
  // y is the local name "a" in the namespace "urn:fresh", which no wildcard
  // lists.

  using word = std::vector<qname>;

  qname
  name(char c) {
    if (c == 'x') return qname{"urn:o", "a"};
    if (c == 'y') return qname{"urn:fresh", "a"};
    const auto lower =
        static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return qname{c == lower ? "" : "urn:n", std::string(1, lower)};
  }

  word
  word_of(const std::string& letters) {
    word w;
    for (char c : letters)
      w.push_back(name(c));
    return w;
  }

  word
  slice(const word& w, std::size_t begin, std::size_t end) {
    return word(w.begin() + static_cast<std::ptrdiff_t>(begin),
                w.begin() + static_cast<std::ptrdiff_t>(end));
  }

  word
  concatenate(word first, const word& second) {
    first.insert(first.end(), second.begin(), second.end());
    return first;
  }

  std::string
  describe(const word& w) {
    std::string out = "<";
    for (const auto& n : w)
      out += " {" + n.namespace_uri() + "}" + n.local_name();
    return out + " >";
  }

  // -- Reference expressions --------------------------------------------
  //
  // A test-side syntax tree.  The tests build a content_model from it with
  // the public constructors, and match it with ref_matches().

  enum class ref_kind {
    empty,
    epsilon,
    element,
    sequence,
    choice,
    interleave,
    repeat
  };

  // The reference form of a name_test: the form, the list of namespaces or
  // the one name, and the excluded names.  ref_test_matches() follows the
  // meaning of name_test directly.
  enum class ref_form { exact, any, in, not_in };

  struct ref_test {
    ref_form form = ref_form::exact;
    char symbol = 'a';             // exact
    std::vector<std::string> uris; // in, not_in
    std::vector<qname> excluded;   // any, in, not_in
  };

  struct ref_expr {
    ref_kind kind = ref_kind::empty;
    ref_test test;      // element: the test on the name
    std::size_t id = 0; // element: the leaf id
    std::vector<ref_expr> children;
    occurrence range;
  };

  ref_expr
  ref_leaf(ref_kind kind, char symbol = 'a') {
    return ref_expr{kind, ref_test{ref_form::exact, symbol, {}, {}}, 0, {}, {}};
  }

  ref_expr
  ref_element(ref_test test, std::size_t id) {
    return ref_expr{ref_kind::element, std::move(test), id, {}, {}};
  }

  ref_expr
  ref_node(ref_kind kind, ref_expr left, ref_expr right) {
    return ref_expr{kind, {}, 0, {std::move(left), std::move(right)}, {}};
  }

  ref_expr
  ref_repeat(ref_expr body, occurrence range) {
    return ref_expr{ref_kind::repeat, {}, 0, {std::move(body)}, range};
  }

  bool
  ref_test_matches(const ref_test& t, const qname& n) {
    const bool listed = std::find(t.uris.begin(), t.uris.end(),
                                  n.namespace_uri()) != t.uris.end();
    bool base = false;
    switch (t.form) {
      case ref_form::exact:
        base = n == name(t.symbol);
        break;
      case ref_form::any:
        base = true;
        break;
      case ref_form::in:
        base = listed;
        break;
      case ref_form::not_in:
        base = !listed;
        break;
    }
    return base && std::find(t.excluded.begin(), t.excluded.end(), n) ==
                       t.excluded.end();
  }

  name_test
  build_test(const ref_test& t) {
    switch (t.form) {
      case ref_form::exact:
        return name_test::exactly(name(t.symbol)).excluding(t.excluded);
      case ref_form::any:
        return name_test::any_namespace().excluding(t.excluded);
      case ref_form::in:
        return name_test::in_namespaces(t.uris).excluding(t.excluded);
      case ref_form::not_in:
        return name_test::not_in_namespaces(t.uris).excluding(t.excluded);
    }
    return name_test::any_namespace();
  }

  std::string
  describe(const ref_test& t) {
    std::string out;
    switch (t.form) {
      case ref_form::exact:
        out = std::string(1, t.symbol);
        if (!t.excluded.empty()) out += " minus [" + describe(t.excluded) + "]";
        return out;
      case ref_form::any:
        out = "any";
        break;
      case ref_form::in:
        out = "in";
        break;
      case ref_form::not_in:
        out = "not_in";
        break;
    }
    out += "[";
    for (const auto& u : t.uris)
      out += " '" + u + "'";
    out += " ]";
    if (!t.excluded.empty()) out += " minus [" + describe(t.excluded) + "]";
    return out;
  }

  std::string
  describe(const ref_expr& r) {
    switch (r.kind) {
      case ref_kind::empty:
        return "empty";
      case ref_kind::epsilon:
        return "epsilon";
      case ref_kind::element:
        return describe(r.test) + (r.id == 0 ? "" : "#" + std::to_string(r.id));
      case ref_kind::sequence:
        return "(" + describe(r.children[0]) + " . " + describe(r.children[1]) +
               ")";
      case ref_kind::choice:
        return "(" + describe(r.children[0]) + " | " + describe(r.children[1]) +
               ")";
      case ref_kind::interleave:
        return "(" + describe(r.children[0]) + " & " + describe(r.children[1]) +
               ")";
      case ref_kind::repeat:
        return describe(r.children[0]) + "{" +
               std::to_string(r.range.min_occurs) + "," +
               (r.range.is_unbounded() ? std::string("*")
                                       : std::to_string(r.range.max_occurs)) +
               "}";
    }
    return "?";
  }

  // Builds the model of r.  `make_leaf` builds the model of each element
  // leaf, so that a property can change one leaf.
  using leaf_builder = std::function<content_model(const ref_expr&)>;

  content_model
  build_with(const ref_expr& r, const leaf_builder& make_leaf) {
    const auto child = [&](std::size_t i) {
      return build_with(r.children[i], make_leaf);
    };
    switch (r.kind) {
      case ref_kind::empty:
        return content_model::empty();
      case ref_kind::epsilon:
        return content_model::epsilon();
      case ref_kind::element:
        return make_leaf(r);
      case ref_kind::sequence:
        return content_model::sequence(child(0), child(1));
      case ref_kind::choice:
        return content_model::choice(child(0), child(1));
      case ref_kind::interleave:
        return content_model::interleave(child(0), child(1));
      case ref_kind::repeat:
        return content_model::repeat(child(0), r.range);
    }
    return content_model::empty();
  }

  content_model
  build(const ref_expr& r) {
    return build_with(r, [](const ref_expr& leaf) {
      return content_model::leaf(build_test(leaf.test), leaf.id);
    });
  }

  // -- The reference matcher ----------------------------------------------

  bool
  ref_matches(const ref_expr& r, const word& w);

  // w is in L(first . second) if some split of w puts the two parts in the
  // two languages.
  bool
  ref_sequence_matches(const ref_expr& first, const ref_expr& second,
                       const word& w) {
    for (std::size_t i = 0; i <= w.size(); ++i)
      if (ref_matches(first, slice(w, 0, i)) &&
          ref_matches(second, slice(w, i, w.size())))
        return true;
    return false;
  }

  // w is in L(left & right) if some division of w into two subsequences
  // (not necessarily contiguous) puts the two parts in the two languages.
  bool
  ref_interleave_matches(const ref_expr& left, const ref_expr& right,
                         const word& w) {
    const std::size_t divisions = std::size_t{1} << w.size();
    for (std::size_t mask = 0; mask < divisions; ++mask) {
      word in_left, in_right;
      for (std::size_t i = 0; i < w.size(); ++i)
        ((mask >> i) & 1u ? in_left : in_right).push_back(w[i]);
      if (ref_matches(left, in_left) && ref_matches(right, in_right))
        return true;
    }
    return false;
  }

  // w is a concatenation of exactly k non-empty members of L(body).
  bool
  ref_nonempty_parts(const ref_expr& body, std::size_t k, const word& w) {
    if (k == 0) return w.empty();
    for (std::size_t i = 1; i <= w.size(); ++i)
      if (ref_matches(body, slice(w, 0, i)) &&
          ref_nonempty_parts(body, k - 1, slice(w, i, w.size())))
        return true;
    return false;
  }

  // w is in L(body{n,m}) if w is a concatenation of k members of L(body)
  // for some n <= k <= m.  The search uses non-empty parts only:
  //   - if <> is not in L(body), every part is non-empty anyway;
  //   - if <> is in L(body), empty parts can fill any count from 0 to m, so
  //     only the non-empty parts matter and their number is at most
  //     min(m, |w|).
  bool
  ref_repeat_matches(const ref_expr& body, occurrence range, const word& w) {
    const bool body_nullable = ref_matches(body, word{});
    if (w.empty()) return range.min_occurs == 0 || body_nullable;
    const std::size_t fewest = body_nullable ? 0 : range.min_occurs;
    const std::size_t most = std::min(range.max_occurs, w.size());
    for (std::size_t k = std::max<std::size_t>(fewest, 1); k <= most; ++k)
      if (ref_nonempty_parts(body, k, w)) return true;
    return false;
  }

  bool
  ref_matches(const ref_expr& r, const word& w) {
    switch (r.kind) {
      case ref_kind::empty:
        return false;
      case ref_kind::epsilon:
        return w.empty();
      case ref_kind::element:
        return w.size() == 1 && ref_test_matches(r.test, w[0]);
      case ref_kind::sequence:
        return ref_sequence_matches(r.children[0], r.children[1], w);
      case ref_kind::choice:
        return ref_matches(r.children[0], w) || ref_matches(r.children[1], w);
      case ref_kind::interleave:
        return ref_interleave_matches(r.children[0], r.children[1], w);
      case ref_kind::repeat:
        return ref_repeat_matches(r.children[0], r.range, w);
    }
    return false;
  }

  // -- Generators ---------------------------------------------------------

  constexpr const char* alphabet = "abcABxy";

  // The longest word that a property gives to ref_matches(), whose cost is
  // exponential in the length.
  constexpr std::size_t longest_word = 8;

  rc::Gen<char>
  gen_symbol() {
    return rc::gen::elementOf(std::string(alphabet));
  }

  // A leaf id from a small range, so that different leaves often share an
  // id.
  rc::Gen<std::size_t>
  gen_id() {
    return rc::gen::inRange<std::size_t>(0, 3);
  }

  // A wildcard: any name, the names in some namespaces, or the names not in
  // some namespaces, less a few names.  The namespaces "" and "urn:n" are
  // those of the alphabet, and so is "urn:o".  A name in "urn:fresh" is in
  // none of the listed namespaces.
  rc::Gen<ref_test>
  gen_wildcard() {
    const std::vector<std::string> namespaces{"", "urn:n", "urn:o"};
    return rc::gen::apply(
        [](int shape, std::vector<std::string> uris,
           std::vector<qname> excluded, bool exclude) {
          ref_test t;
          t.form = shape == 0   ? ref_form::any
                   : shape == 1 ? ref_form::in
                                : ref_form::not_in;
          t.uris = shape == 0 ? std::vector<std::string>{} : std::move(uris);
          if (exclude) t.excluded = std::move(excluded);
          return t;
        },
        rc::gen::inRange(0, 3),
        rc::gen::resize(2, rc::gen::container<std::vector<std::string>>(
                               rc::gen::elementOf(namespaces))),
        rc::gen::resize(2, rc::gen::container<std::vector<qname>>(
                               rc::gen::map(gen_symbol(), name))),
        rc::gen::arbitrary<bool>());
  }

  // Often no excluded name, and sometimes a few.  An exact test that excludes
  // its own name matches no name.
  rc::Gen<std::vector<qname>>
  gen_exclusions() {
    return rc::gen::weightedOneOf<std::vector<qname>>(
        {{3, rc::gen::just(std::vector<qname>{})},
         {1, rc::gen::resize(2, rc::gen::container<std::vector<qname>>(
                                    rc::gen::map(gen_symbol(), name)))}});
  }

  rc::Gen<occurrence>
  gen_range() {
    return rc::gen::mapcat(
        rc::gen::inRange<std::size_t>(0, 3), [](std::size_t min) {
          return rc::gen::map(
              rc::gen::oneOf(rc::gen::inRange<std::size_t>(min, 4),
                             rc::gen::just(unbounded)),
              [min](std::size_t max) { return occurrence{min, max}; });
        });
  }

  // The ranges of a nested repeat.  The generator gen_range() makes a gap
  // seldom, so half of the pairs have a gap on purpose: the inner repeat has
  // two or more children in each group, and the outer repeat can have none
  // or one group and more than one group.
  rc::Gen<std::pair<occurrence, occurrence>>
  gen_nested_ranges() {
    auto gapped = rc::gen::apply(
        [](std::size_t group, bool wide_group, std::size_t first_group,
           std::size_t last_group, bool open) {
          return std::pair{
              occurrence{group, group + (wide_group ? 1 : 0)},
              occurrence{first_group, open ? unbounded : last_group}};
        },
        rc::gen::inRange<std::size_t>(2, 5), rc::gen::arbitrary<bool>(),
        rc::gen::inRange<std::size_t>(0, 2),
        rc::gen::inRange<std::size_t>(2, 7), rc::gen::arbitrary<bool>());
    return rc::gen::oneOf(rc::gen::pair(gen_range(), gen_range()),
                          std::move(gapped));
  }

  rc::Gen<ref_expr>
  gen_ref_expr(int depth);

  // An expression whose language contains <>.  The derivative rules have
  // special cases for a nullable first part of a sequence and for a
  // nullable repeat body, so the generator puts such parts there often.
  rc::Gen<ref_expr>
  gen_nullable(int depth) {
    if (depth == 0) return rc::gen::just(ref_leaf(ref_kind::epsilon));
    return rc::gen::lazy([depth] {
      auto optional = rc::gen::map(
          rc::gen::pair(gen_ref_expr(depth - 1),
                        rc::gen::inRange<std::size_t>(1, 4)),
          [](std::pair<ref_expr, std::size_t> p) {
            return ref_repeat(std::move(p.first), occurrence{0, p.second});
          });
      auto or_epsilon = rc::gen::map(gen_ref_expr(depth - 1), [](ref_expr r) {
        return ref_node(ref_kind::choice, ref_leaf(ref_kind::epsilon),
                        std::move(r));
      });
      return rc::gen::oneOf(rc::gen::just(ref_leaf(ref_kind::epsilon)),
                            optional, or_epsilon);
    });
  }

  rc::Gen<ref_expr>
  gen_part(int depth) {
    return rc::gen::weightedOneOf<ref_expr>(
        {{2, gen_ref_expr(depth)}, {1, gen_nullable(depth)}});
  }

  rc::Gen<ref_expr>
  gen_ref_expr(int depth) {
    // An empty leaf makes most of its parents empty, so it is rare.
    auto leaf = rc::gen::weightedOneOf<ref_expr>(
        {{1, rc::gen::just(ref_leaf(ref_kind::empty))},
         {2, rc::gen::just(ref_leaf(ref_kind::epsilon))},
         {6, rc::gen::apply(
                 [](char c, std::vector<qname> excluded, std::size_t id) {
                   return ref_element(
                       ref_test{ref_form::exact, c, {}, std::move(excluded)},
                       id);
                 },
                 gen_symbol(), gen_exclusions(), gen_id())},
         {3, rc::gen::apply(
                 [](ref_test t, std::size_t id) {
                   return ref_element(std::move(t), id);
                 },
                 gen_wildcard(), gen_id())}});
    if (depth == 0) return leaf;

    return rc::gen::lazy([depth, leaf] {
      auto binary = [depth](ref_kind kind, rc::Gen<ref_expr> first) {
        return rc::gen::map(
            rc::gen::pair(std::move(first), gen_ref_expr(depth - 1)),
            [kind](std::pair<ref_expr, ref_expr> p) {
              return ref_node(kind, std::move(p.first), std::move(p.second));
            });
      };
      auto repeat =
          rc::gen::map(rc::gen::pair(gen_part(depth - 1), gen_range()),
                       [](std::pair<ref_expr, occurrence> p) {
                         return ref_repeat(std::move(p.first), p.second);
                       });
      // Composite nodes carry the derivative rules, so they are common.
      return rc::gen::weightedOneOf<ref_expr>(
          {{1, leaf},
           {3, binary(ref_kind::sequence, gen_part(depth - 1))},
           {3, binary(ref_kind::choice, gen_ref_expr(depth - 1))},
           {3, binary(ref_kind::interleave, gen_ref_expr(depth - 1))},
           {3, repeat}});
    });
  }

  rc::Gen<ref_expr>
  gen_ref_expr() {
    return rc::gen::mapcat(rc::gen::inRange(1, 4),
                           [](int depth) { return gen_ref_expr(depth); });
  }

  rc::Gen<word>
  gen_word() {
    return rc::gen::mapcat(
        rc::gen::inRange<std::size_t>(0, longest_word + 1), [](std::size_t n) {
          return rc::gen::map(rc::gen::container<std::string>(n, gen_symbol()),
                              word_of);
        });
  }

  // A random word in L(r), or nothing if L(r) is empty.  Call it only
  // inside a property.
  std::optional<word>
  sample_member(const ref_expr& r);

  // A random merge of two words that keeps the order inside each word.
  word
  random_merge(const word& left, const word& right) {
    word merged;
    std::size_t i = 0, j = 0;
    while (i < left.size() || j < right.size()) {
      const bool take_left =
          j == right.size() || (i < left.size() && *rc::gen::arbitrary<bool>());
      merged.push_back(take_left ? left[i++] : right[j++]);
    }
    return merged;
  }

  // A random name in the alphabet that the test accepts, as a one-name word.
  std::optional<word>
  sample_name(const ref_test& test) {
    word candidates;
    for (char c : std::string(alphabet))
      if (ref_test_matches(test, name(c))) candidates.push_back(name(c));
    if (candidates.empty()) return std::nullopt;
    return word{
        candidates[*rc::gen::inRange<std::size_t>(0, candidates.size())]};
  }

  std::optional<word>
  sample_repeat(const ref_expr& body, occurrence range) {
    const std::size_t most =
        range.is_unbounded() ? range.min_occurs + 3
                             : std::min(range.max_occurs, range.min_occurs + 3);
    const std::size_t count =
        *rc::gen::inRange<std::size_t>(range.min_occurs, most + 1);
    word result;
    for (std::size_t k = 0; k < count; ++k) {
      auto part = sample_member(body);
      if (!part)
        return range.min_occurs == 0 ? std::optional<word>(word{})
                                     : std::nullopt;
      result = concatenate(std::move(result), *part);
    }
    return result;
  }

  std::optional<word>
  sample_member(const ref_expr& r) {
    switch (r.kind) {
      case ref_kind::empty:
        return std::nullopt;
      case ref_kind::epsilon:
        return word{};
      case ref_kind::element:
        return sample_name(r.test);
      case ref_kind::sequence: {
        auto first = sample_member(r.children[0]);
        auto second = sample_member(r.children[1]);
        if (!first || !second) return std::nullopt;
        return concatenate(std::move(*first), *second);
      }
      case ref_kind::choice: {
        const bool left_first = *rc::gen::arbitrary<bool>();
        auto picked = sample_member(r.children[left_first ? 0 : 1]);
        return picked ? picked : sample_member(r.children[left_first ? 1 : 0]);
      }
      case ref_kind::interleave: {
        auto left = sample_member(r.children[0]);
        auto right = sample_member(r.children[1]);
        if (!left || !right) return std::nullopt;
        return random_merge(*left, *right);
      }
      case ref_kind::repeat:
        return sample_repeat(r.children[0], r.range);
    }
    return std::nullopt;
  }

  // One small random edit: insert, remove, or swap two neighbours.
  word
  mutate(word w) {
    const int edit = *rc::gen::inRange(0, 3);
    if (edit == 0 || w.empty()) {
      const auto at = *rc::gen::inRange<std::size_t>(0, w.size() + 1);
      w.insert(w.begin() + static_cast<std::ptrdiff_t>(at),
               name(*gen_symbol()));
    } else if (edit == 1) {
      const auto at = *rc::gen::inRange<std::size_t>(0, w.size());
      w.erase(w.begin() + static_cast<std::ptrdiff_t>(at));
    } else if (w.size() >= 2) {
      const auto at = *rc::gen::inRange<std::size_t>(0, w.size() - 1);
      std::swap(w[at], w[at + 1]);
    }
    return w;
  }

  // A word to test r with: a member of L(r), a near miss, or a random word.
  // Random words over a small alphabet are seldom in L(r), so most words
  // come from the first two sources.  No word is longer than
  // longest_word + 1.  Call it only inside a property.
  word
  word_for(const ref_expr& r) {
    auto member = sample_member(r);
    const bool short_member = member && member->size() <= longest_word;
    const int source = *rc::gen::inRange(0, 3);
    if (short_member && source == 0) return *member;
    if (short_member && source == 1) return mutate(*member);
    return *gen_word();
  }

  // A first name and a rest, from a word to test r with.
  std::pair<qname, word>
  split_word_for(const ref_expr& r) {
    auto w = word_for(r);
    if (w.empty()) return {name(*gen_symbol()), word{}};
    return {w.front(), slice(w, 1, w.size())};
  }

  // Both sides of a language law must agree with the reference matcher.
  void
  assert_same_language(const content_model& lhs, const content_model& rhs,
                       const ref_expr& meaning, const word& w) {
    RC_LOG() << "meaning: " << describe(meaning) << "\n"
             << "word: " << describe(w) << "\n";
    const bool expected = ref_matches(meaning, w);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(accepts(lhs, w) == expected);
    RC_ASSERT(accepts(rhs, w) == expected);
  }

} // namespace

// -- Examples: the meaning of each constructor --------------------------

TEST_CASE("content_model: empty matches no sequence", "[validation]") {
  CHECK_FALSE(accepts(content_model::empty(), word_of("")));
  CHECK_FALSE(accepts(content_model::empty(), word_of("a")));
}

TEST_CASE("content_model: epsilon matches only the empty sequence",
          "[validation]") {
  CHECK(accepts(content_model::epsilon(), word_of("")));
  CHECK_FALSE(accepts(content_model::epsilon(), word_of("a")));
}

TEST_CASE("content_model: element matches its own name only", "[validation]") {
  auto a = content_model::element(name('a'));
  CHECK(accepts(a, word_of("a")));
  CHECK_FALSE(accepts(a, word_of("b")));
  CHECK_FALSE(accepts(a, word_of("")));
  CHECK_FALSE(accepts(a, word_of("aa")));
}

TEST_CASE("content_model: element names compare namespace and local name",
          "[validation]") {
  auto a = content_model::element(qname{"urn:x", "a"});
  CHECK(accepts(a, word{qname{"urn:x", "a"}}));
  CHECK_FALSE(accepts(a, word{qname{"urn:y", "a"}}));
}

TEST_CASE("content_model: sequence keeps the order", "[validation]") {
  auto ab = content_model::sequence(content_model::element(name('a')),
                                    content_model::element(name('b')));
  CHECK(accepts(ab, word_of("ab")));
  CHECK_FALSE(accepts(ab, word_of("ba")));
  CHECK_FALSE(accepts(ab, word_of("a")));
}

TEST_CASE("content_model: sequence skips a first part that can be empty",
          "[validation]") {
  auto maybe_a_then_b = content_model::sequence(
      content_model::repeat(content_model::element(name('a')),
                            occurrence{0, 1}),
      content_model::element(name('b')));
  CHECK(accepts(maybe_a_then_b, word_of("b")));
  CHECK(accepts(maybe_a_then_b, word_of("ab")));
}

TEST_CASE("content_model: choice matches either side", "[validation]") {
  auto a_or_b = content_model::choice(content_model::element(name('a')),
                                      content_model::element(name('b')));
  CHECK(accepts(a_or_b, word_of("a")));
  CHECK(accepts(a_or_b, word_of("b")));
  CHECK_FALSE(accepts(a_or_b, word_of("ab")));
}

TEST_CASE("content_model: interleave matches the parts in any order",
          "[validation]") {
  auto a_and_b = content_model::interleave(content_model::element(name('a')),
                                           content_model::element(name('b')));
  CHECK(accepts(a_and_b, word_of("ab")));
  CHECK(accepts(a_and_b, word_of("ba")));
  CHECK_FALSE(accepts(a_and_b, word_of("a")));
  CHECK_FALSE(accepts(a_and_b, word_of("aab")));
}

TEST_CASE("content_model: repeat enforces the occurrence range",
          "[validation]") {
  auto a2to3 = content_model::repeat(content_model::element(name('a')),
                                     occurrence{2, 3});
  CHECK_FALSE(accepts(a2to3, word_of("a")));
  CHECK(accepts(a2to3, word_of("aa")));
  CHECK(accepts(a2to3, word_of("aaa")));
  CHECK_FALSE(accepts(a2to3, word_of("aaaa")));
}

TEST_CASE("content_model: repeat refuses a range with min above max",
          "[validation]") {
  CHECK_THROWS_AS(content_model::repeat(content_model::element(name('a')),
                                        occurrence{3, 2}),
                  std::invalid_argument);
}

TEST_CASE("content_model: a repeat of empty matches only when it may be "
          "absent",
          "[validation]") {
  CHECK(accepts(content_model::repeat(content_model::empty(), occurrence{0, 2}),
                word_of("")));
  CHECK_FALSE(
      accepts(content_model::repeat(content_model::empty(), occurrence{1, 2}),
              word_of("")));
}

TEST_CASE("content_model: unbounded repeat has no upper limit",
          "[validation]") {
  auto many = content_model::repeat(content_model::element(name('a')),
                                    occurrence{1, unbounded});
  CHECK_FALSE(accepts(many, word_of("")));
  CHECK(accepts(many, word_of(std::string(50, 'a'))));
}

TEST_CASE("content_model: a large bound does not expand into states",
          "[validation]") {
  // maxOccurs="1000000" must cost a counter, not a million states, or this
  // test does not finish.
  auto big = content_model::repeat(content_model::element(name('a')),
                                   occurrence{0, 1'000'000});
  CHECK(accepts(big, word(10'000, name('a'))));
}

TEST_CASE("content_model: nullable means the empty sequence matches",
          "[validation]") {
  CHECK(nullable(content_model::epsilon()));
  CHECK_FALSE(nullable(content_model::empty()));
  CHECK_FALSE(nullable(content_model::element(name('a'))));
}

TEST_CASE("content_model: a repeat of a nullable body is nullable",
          "[validation]") {
  // (a?){1,2}: each required iteration can be empty.
  auto maybe_a = content_model::repeat(content_model::element(name('a')),
                                       occurrence{0, 1});
  CHECK(nullable(content_model::repeat(maybe_a, occurrence{1, 2})));
  CHECK_FALSE(nullable(content_model::repeat(content_model::element(name('a')),
                                             occurrence{1, 2})));
}

TEST_CASE("content_model: derivatives stay small along long sequences",
          "[validation]") {
  // Without the simplifications of the constructors, each of these models
  // grows at each child: by one node for the sequence and choice
  // identities, and to twice its size for the deduplication in choice
  // (interleave of a* with a*).
  using cm = content_model;
  const auto a = [] { return cm::element(name('a')); };
  const auto b = [] { return cm::element(name('b')); };
  const auto star = [](cm m) {
    return cm::repeat(std::move(m), occurrence{0, unbounded});
  };

  struct example {
    const char* label;
    cm model;
    std::string children;
  };

  const std::vector<example> examples{
      {"a*", star(a()), std::string(200, 'a')},
      {"(a|b)*", star(cm::choice(a(), b())),
       std::string(100, 'a') + std::string(100, 'b')},
      {"a* & a*", cm::interleave(star(a()), star(a())), std::string(200, 'a')},
      {"a* . b*", cm::sequence(star(a()), star(b())),
       std::string(100, 'a') + std::string(100, 'b')},
      {"a{0,1000000}", cm::repeat(a(), occurrence{0, 1'000'000}),
       std::string(200, 'a')},
  };
  for (const auto& e : examples) {
    INFO(e.label);
    auto rest = e.model;
    // Stop at the first growth: a model that doubles at each child would
    // otherwise not finish.
    bool grew = false;
    for (const auto& child : word_of(e.children)) {
      rest = derive(rest, child);
      grew = size(rest) > size(e.model);
      if (grew) break;
    }
    CHECK_FALSE(grew);
    CHECK(nullable(rest));
  }
}

// -- Laws: agreement with the meaning ----------------------------------

TEST_CASE("content_model law: accepts agrees with the reference matcher",
          "[validation][property]") {
  CHECK(rc::check([] {
    auto r = *gen_ref_expr();
    auto w = word_for(r);
    RC_LOG() << describe(r) << " on " << describe(w) << "\n";
    const bool expected = ref_matches(r, w);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(accepts(build(r), w) == expected);
  }));
}

TEST_CASE("content_model law: nullable is membership of the empty sequence",
          "[validation][property]") {
  CHECK(rc::check([] {
    auto r = *gen_ref_expr();
    RC_LOG() << describe(r) << "\n";
    const bool expected = ref_matches(r, word{});
    RC_CLASSIFY(expected, "nullable");
    RC_ASSERT(nullable(build(r)) == expected);
  }));
}

TEST_CASE("content_model law: one derivative removes the first name",
          "[validation][property]") {
  // accepts(derive(m, x), w) == (x·w is in L(m)).  This checks one derive
  // step against the meaning, so a failure names the step that broke.
  CHECK(rc::check([] {
    auto r = *gen_ref_expr();
    auto [x, w] = split_word_for(r);
    const auto xw = concatenate(word{x}, w);
    RC_LOG() << describe(r) << " on " << describe(xw) << "\n";
    const bool expected = ref_matches(r, xw);
    RC_CLASSIFY(expected, "member");
    RC_ASSERT(accepts(derive(build(r), x), w) == expected);
  }));
}

TEST_CASE("content_model law: the derivative distributes over choice",
          "[validation][property]") {
  CHECK(rc::check([] {
    auto a = *gen_ref_expr();
    auto b = *gen_ref_expr();
    const auto a_or_b = ref_node(ref_kind::choice, a, b);
    auto [x, w] = split_word_for(a_or_b);
    const auto xw = concatenate(word{x}, w);
    RC_LOG() << describe(a_or_b) << " on " << describe(xw) << "\n";
    const bool expected = ref_matches(a_or_b, xw);
    RC_CLASSIFY(expected, "member");
    const auto ma = build(a);
    const auto mb = build(b);
    RC_ASSERT(accepts(derive(content_model::choice(ma, mb), x), w) == expected);
    RC_ASSERT(accepts(content_model::choice(derive(ma, x), derive(mb, x)), w) ==
              expected);
  }));
}

TEST_CASE("content_model law: the identities keep the language",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto r = *gen_ref_expr();
    const auto w = word_for(r);
    const auto e = ref_leaf(ref_kind::epsilon);
    const auto z = ref_leaf(ref_kind::empty);
    // Each side is built from r again, so that no two models share nodes.
    assert_same_language(cm::sequence(cm::epsilon(), build(r)),
                         cm::sequence(build(r), cm::epsilon()),
                         ref_node(ref_kind::sequence, e, r), w);
    assert_same_language(cm::choice(build(r), cm::empty()),
                         cm::choice(build(r), build(r)),
                         ref_node(ref_kind::choice, r, z), w);
    assert_same_language(cm::interleave(cm::epsilon(), build(r)),
                         cm::repeat(build(r), occurrence{1, 1}),
                         ref_node(ref_kind::interleave, e, r), w);
    assert_same_language(cm::sequence(cm::empty(), build(r)),
                         cm::interleave(build(r), cm::empty()),
                         ref_node(ref_kind::sequence, z, r), w);
  }));
}

// -- Laws: the algebra --------------------------------------------------

TEST_CASE("content_model law: choice and interleave are commutative",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto a = *gen_ref_expr();
    const auto b = *gen_ref_expr();
    const auto choice_ab = ref_node(ref_kind::choice, a, b);
    assert_same_language(cm::choice(build(a), build(b)),
                         cm::choice(build(b), build(a)), choice_ab,
                         word_for(choice_ab));
    const auto both = ref_node(ref_kind::interleave, a, b);
    assert_same_language(cm::interleave(build(a), build(b)),
                         cm::interleave(build(b), build(a)), both,
                         word_for(both));
  }));
}

TEST_CASE("content_model law: sequence, choice and interleave are "
          "associative",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto a = *gen_ref_expr();
    const auto b = *gen_ref_expr();
    const auto c = *gen_ref_expr();
    const auto kind = *rc::gen::element(ref_kind::sequence, ref_kind::choice,
                                        ref_kind::interleave);
    const auto combine = [kind](cm x, cm y) {
      switch (kind) {
        case ref_kind::sequence:
          return cm::sequence(std::move(x), std::move(y));
        case ref_kind::choice:
          return cm::choice(std::move(x), std::move(y));
        default:
          return cm::interleave(std::move(x), std::move(y));
      }
    };
    const auto meaning = ref_node(kind, ref_node(kind, a, b), c);
    assert_same_language(combine(combine(build(a), build(b)), build(c)),
                         combine(build(a), combine(build(b), build(c))),
                         meaning, word_for(meaning));
  }));
}

TEST_CASE("content_model law: sequence and interleave distribute over "
          "choice",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto a = *gen_ref_expr();
    const auto b = *gen_ref_expr();
    const auto c = *gen_ref_expr();
    const auto a_or_b = ref_node(ref_kind::choice, a, b);

    // (a|b) . c == a.c | b.c
    const auto seq_right = ref_node(ref_kind::sequence, a_or_b, c);
    assert_same_language(cm::sequence(cm::choice(build(a), build(b)), build(c)),
                         cm::choice(cm::sequence(build(a), build(c)),
                                    cm::sequence(build(b), build(c))),
                         seq_right, word_for(seq_right));

    // c . (a|b) == c.a | c.b
    const auto seq_left = ref_node(ref_kind::sequence, c, a_or_b);
    assert_same_language(cm::sequence(build(c), cm::choice(build(a), build(b))),
                         cm::choice(cm::sequence(build(c), build(a)),
                                    cm::sequence(build(c), build(b))),
                         seq_left, word_for(seq_left));

    // (a|b) & c == a&c | b&c
    const auto both = ref_node(ref_kind::interleave, a_or_b, c);
    assert_same_language(
        cm::interleave(cm::choice(build(a), build(b)), build(c)),
        cm::choice(cm::interleave(build(a), build(c)),
                   cm::interleave(build(b), build(c))),
        both, word_for(both));
  }));
}

// -- Laws: repeat ---------------------------------------------------------

namespace {

  std::size_t
  plus_one(std::size_t n) {
    return n == unbounded ? unbounded : n + 1;
  }

  std::size_t
  sum(std::size_t x, std::size_t y) {
    return x == unbounded || y == unbounded ? unbounded : x + y;
  }

} // namespace

TEST_CASE("content_model law: a repeat unrolls one iteration",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto a = *gen_part(2);
    const auto range = *gen_range();
    // a{n+1,k+1} == a . a{n,k}
    const auto one_more =
        occurrence{range.min_occurs + 1, plus_one(range.max_occurs)};
    const auto meaning = ref_repeat(a, one_more);
    assert_same_language(cm::repeat(build(a), one_more),
                         cm::sequence(build(a), cm::repeat(build(a), range)),
                         meaning, word_for(meaning));
    // a{0,k+1} == epsilon | a . a{0,k}
    const auto up_to_k = occurrence{0, range.max_occurs};
    const auto up_to_more = occurrence{0, plus_one(range.max_occurs)};
    const auto optional_meaning = ref_repeat(a, up_to_more);
    assert_same_language(
        cm::repeat(build(a), up_to_more),
        cm::choice(cm::epsilon(),
                   cm::sequence(build(a), cm::repeat(build(a), up_to_k))),
        optional_meaning, word_for(optional_meaning));
  }));
}

TEST_CASE("content_model law: consecutive repeats add their ranges",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto a = *gen_part(2);
    const auto first = *gen_range();
    const auto second = *gen_range();
    const auto total = occurrence{first.min_occurs + second.min_occurs,
                                  sum(first.max_occurs, second.max_occurs)};
    const auto meaning = ref_repeat(a, total);
    assert_same_language(
        cm::sequence(cm::repeat(build(a), first), cm::repeat(build(a), second)),
        cm::repeat(build(a), total), meaning, word_for(meaning));
  }));
}

TEST_CASE("content_model law: a wider range accepts more",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto a = *gen_part(2);
    const auto narrow = *gen_range();
    const auto wide =
        occurrence{narrow.min_occurs == 0 ? 0 : narrow.min_occurs - 1,
                   plus_one(narrow.max_occurs)};
    const auto w = word_for(ref_repeat(a, narrow));
    RC_LOG() << describe(a) << " on " << describe(w) << "\n";
    const auto m = build(a);
    if (accepts(content_model::repeat(m, narrow), w))
      RC_ASSERT(accepts(content_model::repeat(m, wide), w));
  }));
}

TEST_CASE("content_model law: a repeat of one name counts its children",
          "[validation][property]") {
  // accepts(a{n,m}, a^k) == (n <= k <= m), with counts far beyond the range
  // that the reference matcher can check.
  CHECK(rc::check([] {
    const auto n = *rc::gen::inRange<std::size_t>(0, 3000);
    const auto m = *rc::gen::oneOf(rc::gen::inRange<std::size_t>(n, 3000),
                                   rc::gen::just(unbounded));
    const auto last = m == unbounded ? n + 10 : m;
    const auto k =
        *rc::gen::oneOf(rc::gen::inRange<std::size_t>(0, last + 2),
                        rc::gen::element(n, n + 1, last, last + 1,
                                         n == 0 ? std::size_t{0} : n - 1));
    RC_LOG() << "a{" << n << "," << m << "} on a^" << k << "\n";
    const auto model = content_model::repeat(content_model::element(name('a')),
                                             occurrence{n, m});
    RC_ASSERT(accepts(model, word(k, name('a'))) == (n <= k && k <= m));
  }));
}

TEST_CASE("content_model law: repeat refuses exactly the ranges with min "
          "above max",
          "[validation][property]") {
  CHECK(rc::check([] {
    // max is often next to min, where an off-by-one error would show.
    const auto min = *rc::gen::inRange<std::size_t>(1, 1'000'000);
    const auto max = *rc::gen::oneOf(
        rc::gen::inRange<std::size_t>(0, 1'000'000), rc::gen::just(unbounded),
        rc::gen::element(min - 1, min, min + 1));
    const auto body = content_model::element(name('a'));
    if (min > max)
      RC_ASSERT_THROWS_AS(content_model::repeat(body, occurrence{min, max}),
                          std::invalid_argument);
    else
      content_model::repeat(body, occurrence{min, max});
  }));
}

// -- Laws: size -----------------------------------------------------------

TEST_CASE("content_model law: the constructors simplify",
          "[validation][property]") {
  // These identities do not change the language, so only size() can see
  // them.  They keep each derivative small (see "derivatives stay small
  // along long sequences").
  CHECK(rc::check([] {
    using cm = content_model;
    const auto r = *gen_ref_expr();
    RC_LOG() << describe(r) << "\n";
    const auto n = size(build(r));
    RC_ASSERT(size(cm::choice(build(r), build(r))) == n);
    RC_ASSERT(size(cm::choice(build(r), cm::empty())) == n);
    RC_ASSERT(size(cm::choice(cm::empty(), build(r))) == n);
    RC_ASSERT(size(cm::sequence(cm::epsilon(), build(r))) == n);
    RC_ASSERT(size(cm::sequence(build(r), cm::epsilon())) == n);
    RC_ASSERT(size(cm::interleave(cm::epsilon(), build(r))) == n);
    RC_ASSERT(size(cm::interleave(build(r), cm::epsilon())) == n);
    RC_ASSERT(size(cm::repeat(build(r), occurrence{1, 1})) == n);

    const auto one = size(cm::empty());
    RC_ASSERT(size(cm::sequence(cm::empty(), build(r))) == one);
    RC_ASSERT(size(cm::sequence(build(r), cm::empty())) == one);
    RC_ASSERT(size(cm::interleave(cm::empty(), build(r))) == one);
    RC_ASSERT(size(cm::interleave(build(r), cm::empty())) == one);
    // A leaf that matches no name is empty() too.
    const auto none = cm::leaf(name_test::in_namespaces({}), 9);
    RC_ASSERT(size(none) == one);
    RC_ASSERT(size(cm::sequence(build(r), none)) == one);
    RC_ASSERT(size(cm::interleave(none, build(r))) == one);

    const auto range = *gen_range();
    RC_ASSERT(size(cm::repeat(build(r), occurrence{0, 0})) == one);
    RC_ASSERT(size(cm::repeat(cm::epsilon(), range)) == one);
    RC_ASSERT(size(cm::repeat(cm::empty(), range)) == one);
  }));
}

// -- Wildcards and leaf ids: examples -----------------------------------

TEST_CASE("content_model: a wildcard leaf matches the names of its test",
          "[validation]") {
  const auto any_in_n =
      content_model::leaf(name_test::in_namespaces({"urn:n"}), 3);
  CHECK(accepts(any_in_n, word_of("A")));
  CHECK_FALSE(accepts(any_in_n, word_of("a")));
  CHECK_FALSE(accepts(any_in_n, word_of("AA")));
  CHECK_FALSE(accepts(any_in_n, word_of("")));
}

TEST_CASE("content_model: a wildcard repeats like an element", "[validation]") {
  const auto many = content_model::repeat(
      content_model::leaf(name_test::any_namespace(), 1), occurrence{2, 3});
  CHECK_FALSE(accepts(many, word_of("a")));
  CHECK(accepts(many, word_of("aB")));
  CHECK_FALSE(accepts(many, word_of("abAB")));
}

TEST_CASE("content_model: a leaf that matches no name matches no sequence",
          "[validation]") {
  const auto none = content_model::leaf(name_test::in_namespaces({}), 4);
  CHECK_FALSE(accepts(none, word_of("a")));
  CHECK_FALSE(nullable(none));
  CHECK(size(none) == size(content_model::empty()));
  CHECK(first_matches(content_model::sequence(none, content_model::epsilon()),
                      name('a'))
            .empty());
}

TEST_CASE("content_model: a leaf that matches no name makes its parent empty",
          "[validation]") {
  using cm = content_model;
  const auto a = cm::element(name('a'));
  const auto none = cm::leaf(name_test::in_namespaces({}), 4);
  // No word of a . none exists, so no leaf is in first position.
  CHECK(first_matches(cm::sequence(a, none), name('a')).empty());
  CHECK(first_matches(cm::interleave(a, none), name('a')).empty());
  CHECK(first_matches(cm::repeat(none, occurrence{1, 2}), name('a')).empty());
  CHECK(size(cm::sequence(a, none)) == size(cm::empty()));
}

TEST_CASE("content_model: element(n) is the leaf with the test n and id 0",
          "[validation]") {
  const auto n = name('a');
  const auto element = content_model::element(n);
  const auto leaf = content_model::leaf(name_test::exactly(n), 0);
  for (const auto& letters : {"", "a", "b", "A", "aa", "ab", "x", "y"}) {
    CAPTURE(letters);
    CHECK(accepts(element, word_of(letters)) ==
          accepts(leaf, word_of(letters)));
  }
  CHECK(accepts(element, word_of("a")));
  CHECK(first_matches(element, n) == std::vector<content_model::leaf_id>{0});
  CHECK(first_matches(element, name('b')).empty());
}

TEST_CASE("content_model: choice merges two models of the same structure",
          "[validation]") {
  // This test looks at size(), the structure of the model.
  const auto a = content_model::element(name('a'));
  const auto same = content_model::leaf(name_test::exactly(name('a')), 0);
  const auto other_id = content_model::leaf(name_test::exactly(name('a')), 1);
  const auto other_test = content_model::leaf(name_test::any_namespace(), 0);
  CHECK(size(content_model::choice(a, same)) == size(a));
  CHECK(size(content_model::choice(a, other_id)) == 3);
  CHECK(size(content_model::choice(a, other_test)) == 3);
}

TEST_CASE("content_model: first_matches names the leaves in first position",
          "[validation]") {
  using cm = content_model;
  using ids = std::vector<content_model::leaf_id>;
  const auto a = cm::leaf(name_test::exactly(name('a')), 1);
  const auto b = cm::leaf(name_test::exactly(name('b')), 2);
  const auto any = cm::leaf(name_test::any_namespace(), 3);
  const auto maybe_a = cm::repeat(a, occurrence{0, 1});

  CHECK(first_matches(cm::sequence(a, b), name('a')) == ids{1});
  CHECK(first_matches(cm::sequence(a, b), name('b')).empty());
  // The first part can be empty, so the second part is also in first
  // position.
  CHECK(first_matches(cm::sequence(maybe_a, b), name('b')) == ids{2});
  CHECK(first_matches(cm::sequence(maybe_a, any), name('a')) == ids{1, 3});
  CHECK(first_matches(cm::interleave(a, b), name('b')) == ids{2});
  CHECK(first_matches(cm::repeat(a, occurrence{2, 3}), name('a')) == ids{1});
  CHECK(first_matches(cm::epsilon(), name('a')).empty());
  CHECK(first_matches(cm::empty(), name('a')).empty());
}

TEST_CASE("content_model: first_matches puts an element before a wildcard",
          "[validation]") {
  using cm = content_model;
  using ids = std::vector<content_model::leaf_id>;
  const auto a = cm::leaf(name_test::exactly(name('a')), 7);
  const auto any = cm::leaf(name_test::any_namespace(), 1);
  // The wildcard comes first in the model and has the smaller id.
  CHECK(first_matches(cm::choice(any, a), name('a')) == ids{7, 1});
  CHECK(first_matches(cm::choice(any, a), name('b')) == ids{1});
}

TEST_CASE("content_model: first_matches keeps the order of the leaves inside "
          "each group",
          "[validation]") {
  using cm = content_model;
  using ids = std::vector<content_model::leaf_id>;
  const auto a1 = cm::leaf(name_test::exactly(name('a')), 1);
  const auto a2 = cm::leaf(name_test::exactly(name('a')), 2);
  const auto any3 = cm::leaf(name_test::any_namespace(), 3);
  const auto any4 = cm::leaf(name_test::in_namespaces({""}), 4);
  const auto maybe_a1 = cm::repeat(a1, occurrence{0, 1});

  CHECK(first_matches(cm::choice(a1, a2), name('a')) == ids{1, 2});
  CHECK(first_matches(cm::choice(a2, a1), name('a')) == ids{2, 1});
  CHECK(first_matches(cm::sequence(maybe_a1, a2), name('a')) == ids{1, 2});
  CHECK(first_matches(cm::sequence(cm::repeat(a2, occurrence{0, 1}), a1),
                      name('a')) == ids{2, 1});
  CHECK(first_matches(cm::choice(any3, any4), name('a')) == ids{3, 4});
  CHECK(first_matches(cm::choice(any4, any3), name('a')) == ids{4, 3});
  // Both groups at once: each keeps its own order.
  CHECK(first_matches(cm::choice(cm::choice(any4, a2), cm::choice(any3, a1)),
                      name('a')) == ids{2, 1, 4, 3});
}

TEST_CASE("content_model: first_matches lists an id one time", "[validation]") {
  using cm = content_model;
  using ids = std::vector<content_model::leaf_id>;
  const auto a = cm::leaf(name_test::exactly(name('a')), 5);
  const auto any = cm::leaf(name_test::any_namespace(), 5);
  const auto model = cm::choice(cm::choice(any, a), cm::sequence(any, a));
  CHECK(first_matches(model, name('a')) == ids{5});
}

// -- Wildcards and leaf ids: laws ---------------------------------------

namespace {

  void
  collect_leaves(const ref_expr& r, std::vector<ref_expr>& out) {
    if (r.kind == ref_kind::element) out.push_back(r);
    for (const auto& c : r.children)
      collect_leaves(c, out);
  }

  std::vector<ref_expr>
  leaves_of(const ref_expr& r) {
    std::vector<ref_expr> out;
    collect_leaves(r, out);
    return out;
  }

  bool
  has_wildcard(const ref_expr& r) {
    const auto leaves = leaves_of(r);
    return std::any_of(leaves.begin(), leaves.end(), [](const ref_expr& l) {
      return l.test.form != ref_form::exact;
    });
  }

  // The same expression, with the ids 1, 2, 3 ... in the order of the
  // leaves, so that an id names one leaf.
  ref_expr
  number_leaves(ref_expr r, std::size_t& next) {
    if (r.kind == ref_kind::element) r.id = next++;
    for (auto& c : r.children)
      c = number_leaves(std::move(c), next);
    return r;
  }

  // The names that stand for all names: each namespace of the generators,
  // one namespace that no generator lists, and the local names of the
  // alphabet and one more.  Each name test of the generators that can match
  // a name matches one of them.
  std::vector<qname>
  universe() {
    std::vector<qname> names;
    for (const char* ns : {"", "urn:n", "urn:o", "urn:fresh", "urn:other"})
      for (const char* local : {"a", "b", "c", "z"})
        names.emplace_back(ns, local);
    return names;
  }

  // True if L(r) has a word.  This follows the meaning of each constructor
  // and does not use the simplification of content_model.
  bool
  ref_nonempty(const ref_expr& r) {
    switch (r.kind) {
      case ref_kind::empty:
        return false;
      case ref_kind::epsilon:
        return true;
      case ref_kind::element: {
        const auto names = universe();
        return std::any_of(names.begin(), names.end(), [&](const qname& n) {
          return ref_test_matches(r.test, n);
        });
      }
      case ref_kind::sequence:
      case ref_kind::interleave:
        return ref_nonempty(r.children[0]) && ref_nonempty(r.children[1]);
      case ref_kind::choice:
        return ref_nonempty(r.children[0]) || ref_nonempty(r.children[1]);
      case ref_kind::repeat:
        return r.range.min_occurs == 0 || ref_nonempty(r.children[0]);
    }
    return false;
  }

  using id_set = std::set<content_model::leaf_id>;

  id_set
  merged(id_set first, const id_set& second) {
    first.insert(second.begin(), second.end());
    return first;
  }

  // The ids of the leaves that match x and that stand at the start of some
  // word of L(r).  A leaf stands at the start of a word when the parts
  // before it can be empty and the parts after it have a word.
  id_set
  ref_first_ids(const ref_expr& r, const qname& x) {
    const auto first = [&](std::size_t i) {
      return ref_first_ids(r.children[i], x);
    };
    switch (r.kind) {
      case ref_kind::empty:
      case ref_kind::epsilon:
        return {};
      case ref_kind::element:
        return ref_test_matches(r.test, x) ? id_set{r.id} : id_set{};
      case ref_kind::sequence:
        if (ref_nonempty(r.children[0]) && ref_nonempty(r.children[1]))
          return ref_matches(r.children[0], word{}) ? merged(first(0), first(1))
                                                    : first(0);
        else
          return {};
      case ref_kind::choice:
        return merged(first(0), first(1));
      case ref_kind::interleave:
        if (ref_nonempty(r.children[0]) && ref_nonempty(r.children[1]))
          return merged(first(0), first(1));
        else
          return {};
      case ref_kind::repeat:
        if (r.range.max_occurs > 0 && ref_nonempty(r.children[0]))
          return first(0);
        else
          return {};
    }
    return {};
  }

  // True if the ids are in the order of the numbered leaves, inside each
  // group of exact leaves and of wildcard leaves.
  bool
  ordered_in_groups(const std::vector<content_model::leaf_id>& ids,
                    const std::vector<ref_expr>& leaves) {
    const auto exact = [&](content_model::leaf_id id) {
      return std::find_if(leaves.begin(), leaves.end(), [&](const ref_expr& l) {
               return l.id == id;
             })->test.form == ref_form::exact;
    };
    std::vector<content_model::leaf_id> exact_ids, wildcard_ids;
    for (const auto id : ids)
      (exact(id) ? exact_ids : wildcard_ids).push_back(id);
    return std::is_sorted(exact_ids.begin(), exact_ids.end()) &&
           std::is_sorted(wildcard_ids.begin(), wildcard_ids.end());
  }

} // namespace

TEST_CASE("content_model law: wildcards are common in the generated models",
          "[validation][property]") {
  // The laws above run with wildcard leaves.  This one checks that the
  // generator makes them common and that some of them are in a match.
  CHECK(rc::check([] {
    const auto r = *gen_ref_expr();
    const auto w = word_for(r);
    RC_LOG() << describe(r) << " on " << describe(w) << "\n";
    const bool expected = ref_matches(r, w);
    RC_CLASSIFY(has_wildcard(r), "has a wildcard");
    RC_CLASSIFY(has_wildcard(r) && expected, "has a wildcard and matches");
    RC_ASSERT(accepts(build(r), w) == expected);
  }));
}

TEST_CASE("content_model law: first_matches is empty exactly when no word "
          "starts with the name",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto r = *gen_ref_expr();
    const auto model = build(r);
    auto [x, w] = split_word_for(r);
    const auto xw = concatenate(word{x}, w);
    RC_LOG() << describe(r) << " on " << describe(xw) << "\n";
    const auto ids = first_matches(model, x);
    const bool member = ref_matches(r, xw);
    RC_CLASSIFY(member, "x.w is a member");
    RC_CLASSIFY(!ids.empty(), "some leaf matches");
    RC_CLASSIFY(x.namespace_uri() != "" && x.namespace_uri() != "urn:n",
                "x is in a namespace of a wildcard or in a fresh one");
    // A word x.w in L(m) means that some leaf matches x.
    if (member) RC_ASSERT(!ids.empty());
    // The reference oracle: some leaf matches x at the start of a word.
    const auto expected = ref_first_ids(r, x);
    RC_ASSERT(ids.empty() == expected.empty());
    // The oracle agrees with a sampled member that starts with x.
    const auto sampled = sample_member(r);
    if (sampled) RC_ASSERT(ref_nonempty(r));
    if (sampled && !sampled->empty()) {
      RC_ASSERT(!first_matches(model, sampled->front()).empty());
      RC_ASSERT(!ref_first_ids(r, sampled->front()).empty());
    }
  }));
}

TEST_CASE("content_model law: first_matches lists only leaves that match "
          "the name, each id one time",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto r = *gen_ref_expr();
    const auto x = split_word_for(r).first;
    const auto ids = first_matches(build(r), x);
    const auto leaves = leaves_of(r);
    RC_LOG() << describe(r) << " on " << describe(word{x}) << "\n";
    for (const auto id : ids)
      RC_ASSERT(
          std::any_of(leaves.begin(), leaves.end(), [&](const ref_expr& l) {
            return l.id == id && ref_test_matches(l.test, x);
          }));
    RC_ASSERT(std::set<content_model::leaf_id>(ids.begin(), ids.end()).size() ==
              ids.size());
  }));
}

TEST_CASE("content_model law: first_matches finds each leaf that can match "
          "first, elements before wildcards",
          "[validation][property]") {
  // Each leaf gets its own id.  The reference ref_first_ids() says which
  // leaves match x at the start of some word.
  CHECK(rc::check([] {
    std::size_t next = 1;
    const auto numbered = number_leaves(*gen_ref_expr(), next);
    const auto x = split_word_for(numbered).first;
    RC_LOG() << describe(numbered) << " on " << describe(word{x}) << "\n";
    const auto leaves = leaves_of(numbered);
    const auto ids = first_matches(build(numbered), x);

    const auto expected = ref_first_ids(numbered, x);
    RC_CLASSIFY(!expected.empty(), "some leaf first");
    RC_CLASSIFY(expected.size() > 1, "several leaves first");
    RC_ASSERT(std::set<content_model::leaf_id>(ids.begin(), ids.end()) ==
              expected);
    // Inside each group, the order of the leaves in the model.
    RC_ASSERT(ordered_in_groups(ids, leaves));

    // Elements first: no element id is after a wildcard id.
    bool wildcard_seen = false;
    for (const auto id : ids) {
      const auto leaf =
          std::find_if(leaves.begin(), leaves.end(),
                       [&](const ref_expr& l) { return l.id == id; });
      const bool exact = leaf->test.form == ref_form::exact;
      RC_ASSERT(!(exact && wildcard_seen));
      wildcard_seen = wildcard_seen || !exact;
    }
    RC_CLASSIFY(wildcard_seen, "result has a wildcard");
  }));
}

// -- Bounded derivatives: examples ----------------------------------------
//
// A choice is a flat, duplicate-free set of alternatives.  So a derivative
// does not grow with each child, although each child can leave several
// states of a counter alive.

namespace {

  // The largest size() of the models that derive() makes along `children`.
  // Stops at the first model that is larger than `limit`: a model that
  // grows without bound would otherwise not finish.
  std::size_t
  largest_derivative(content_model model, const word& children,
                     std::size_t limit) {
    std::size_t largest = size(model);
    for (const auto& child : children) {
      model = derive(model, child);
      largest = std::max(largest, size(model));
      if (largest > limit) break;
    }
    return largest;
  }

  content_model
  leaf_a(content_model::leaf_id id = 0) {
    return content_model::leaf(name_test::exactly(name('a')), id);
  }

} // namespace

TEST_CASE("content_model: nested bounded repeats keep the derivative small",
          "[validation]") {
  // (a{1,1000}){1,1000} is the language a{1,1000000}, so it is one repeat.
  using cm = content_model;
  const auto model = cm::repeat(cm::repeat(leaf_a(), occurrence{1, 1000}),
                                occurrence{1, 1000});
  const word children(24, name('a'));
  const auto largest = largest_derivative(model, children, 1'000'000);
  INFO("largest derivative: " << largest);
  CHECK(largest <= size(model) + 2);
}

TEST_CASE("content_model: nested repeats with a gap keep the derivative "
          "polynomial",
          "[validation]") {
  // (a{3,4}){1,1000} has the counts 3-4, 6-8, 9-12, ...  One repeat cannot
  // say it.  After n children, a state is a pair: the count of the groups
  // that are done, and the position in the last group.  So the number of
  // alternatives is at most n^2 / 2, and not 2^n.  The set of alternatives
  // has no duplicate.
  using cm = content_model;
  const auto model =
      cm::repeat(cm::repeat(leaf_a(), occurrence{3, 4}), occurrence{1, 1000});
  const word children(24, name('a'));
  const auto largest = largest_derivative(model, children, 1'000'000);
  INFO("largest derivative: " << largest);
  CHECK(largest <= 4 * children.size() * children.size());
}

TEST_CASE("content_model: nested bounded repeats take linear work",
          "[validation]") {
  using cm = content_model;
  const auto model = cm::repeat(cm::repeat(leaf_a(), occurrence{1, 1000}),
                                occurrence{1, 1000});
  const word children(300, name('a'));
  const auto largest = largest_derivative(model, children, 1'000'000);
  INFO("largest derivative: " << largest);
  CHECK(largest <= size(model) + 2);
  CHECK(accepts(model, children));
}

TEST_CASE("content_model: open content keeps the derivative the same size",
          "[validation]") {
  // The shape of xs:all with a wildcard: a? & any*.  Before, each child
  // added one level of nested choice.
  using cm = content_model;
  const auto model =
      cm::interleave(cm::repeat(leaf_a(0), occurrence{0, 1}),
                     cm::repeat(cm::leaf(name_test::any_namespace(), 1),
                                occurrence{0, unbounded}));
  const word children(1000, name('a'));
  const auto largest = largest_derivative(model, children, 1'000'000);
  INFO("largest derivative: " << largest);
  CHECK(largest <= size(model) + 4);
}

TEST_CASE("content_model: xs:all with several members and a wildcard stays "
          "bounded",
          "[validation]") {
  using cm = content_model;
  const auto optional = [](content_model m) {
    return cm::repeat(std::move(m), occurrence{0, 1});
  };
  const auto model = cm::interleave(
      cm::interleave(optional(leaf_a(0)),
                     optional(cm::leaf(name_test::exactly(name('b')), 1))),
      cm::repeat(cm::leaf(name_test::any_namespace(), 2),
                 occurrence{0, unbounded}));
  word children;
  for (int i = 0; i < 300; ++i) {
    children.push_back(name('a'));
    children.push_back(name('b'));
    children.push_back(name('c'));
  }
  const auto largest = largest_derivative(model, children, 1'000'000);
  INFO("largest derivative: " << largest);
  CHECK(largest <= 4 * size(model));
  CHECK(accepts(model, children));
}

// -- A repeat of a repeat --------------------------------------------------

TEST_CASE("content_model: a repeat of a repeat with joining counts is one "
          "repeat",
          "[validation]") {
  using cm = content_model;
  const auto nested = [](occurrence inner, occurrence outer) {
    return cm::repeat(cm::repeat(leaf_a(), inner), outer);
  };
  const auto flat = [](occurrence range) {
    return size(cm::repeat(leaf_a(), range));
  };
  CHECK(size(nested({1, 1000}, {1, 1000})) == flat({1, 1000}));
  CHECK(size(nested({0, 2}, {0, unbounded})) == flat({0, unbounded}));
  CHECK(size(nested({2, unbounded}, {2, 3})) == flat({4, unbounded}));
  CHECK(size(nested({3, 4}, {2, 2})) == flat({6, 8}));
  // The counts have a gap: 0, 3 to 4, 6 to 8.  One repeat cannot say it.
  CHECK(size(nested({3, 4}, {0, 2})) == 1 + flat({3, 4}));
  CHECK(size(nested({3, 4}, {1, 2})) == 1 + flat({3, 4}));

  CHECK(accepts(nested({1, 1000}, {1, 1000}), word(1001, name('a'))));
  CHECK_FALSE(accepts(nested({1, 1000}, {1, 1000}), word{}));
  CHECK_FALSE(accepts(nested({3, 4}, {1, 2}), word(5, name('a'))));
  CHECK(accepts(nested({3, 4}, {1, 2}), word(6, name('a'))));
}

TEST_CASE("content_model law: a repeat of a repeat is one repeat when the "
          "counts join",
          "[validation][property]") {
  // The reference counts the sizes that the nested repeat allows.  When they
  // are one interval, the model is one repeat.  When they have a gap, it
  // stays two.
  CHECK(rc::check([] {
    const auto [inner, outer] = *gen_nested_ranges();
    const auto count = *rc::gen::inRange<std::size_t>(0, 14);
    const auto meaning =
        ref_repeat(ref_repeat(ref_leaf(ref_kind::element), inner), outer);
    const auto model = build(meaning);
    const word w(count, name('a'));
    RC_LOG() << describe(meaning) << " on " << count << " names\n";
    assert_same_language(model, model, meaning, w);

    const auto cap = std::size_t{200};
    std::set<std::size_t> reachable;
    const auto top = outer.is_unbounded() ? cap : outer.max_occurs;
    for (std::size_t k = outer.min_occurs; k <= top; ++k) {
      const auto most = k == 0                 ? 0
                        : inner.is_unbounded() ? cap
                                               : k * inner.max_occurs;
      for (std::size_t t = k * inner.min_occurs; t <= std::min(most, cap); ++t)
        reachable.insert(t);
    }
    bool interval = true;
    for (const auto t : reachable)
      interval =
          interval && (t == *reachable.begin() || reachable.count(t - 1) != 0);
    // A bound of zero makes epsilon().  No reachable count is not possible
    // with these ranges, but the law keeps the case apart.
    const bool zero_bound = inner.max_occurs == 0 || outer.max_occurs == 0;
    const bool no_counts = reachable.empty();
    RC_CLASSIFY(interval, "counts join");
    RC_CLASSIFY(!interval, "counts have a gap");
    RC_CLASSIFY(zero_bound, "excluded: a bound of zero");
    RC_CLASSIFY(no_counts, "excluded: no reachable count");
    if (zero_bound) {
      RC_ASSERT(size(model) == size(content_model::epsilon()));
    } else if (!no_counts) {
      if (interval) {
        // One repeat that is built from the reachable counts.
        const bool open = inner.is_unbounded() || outer.is_unbounded();
        const auto one = content_model::repeat(
            build(ref_leaf(ref_kind::element)),
            occurrence{*reachable.begin(),
                       open ? unbounded : *reachable.rbegin()});
        RC_ASSERT(size(model) == size(one));
      } else {
        // The inner repeat and one repeat of it.
        const auto inner_model =
            build(ref_repeat(ref_leaf(ref_kind::element), inner));
        RC_ASSERT(size(model) == 1 + size(inner_model));
      }
    }
  }));
}

// -- Choice is a set of alternatives --------------------------------------

TEST_CASE("content_model law: choice is commutative, associative and "
          "idempotent in structure",
          "[validation][property]") {
  // The sizes show the structure.  The language laws are in the tests
  // above.
  CHECK(rc::check([] {
    using cm = content_model;
    const auto rx = *gen_ref_expr();
    const auto ry = *gen_ref_expr();
    const auto rz = *gen_ref_expr();
    RC_LOG() << describe(rx) << "\n"
             << describe(ry) << "\n"
             << describe(rz) << "\n";
    const auto x = build(rx);
    const auto y = build(ry);
    const auto z = build(rz);
    const auto xy = size(cm::choice(x, y));
    RC_ASSERT(size(cm::choice(y, x)) == xy);
    RC_ASSERT(size(cm::choice(cm::choice(x, y), z)) ==
              size(cm::choice(x, cm::choice(y, z))));
    RC_ASSERT(size(cm::choice(cm::choice(x, y), cm::choice(y, x))) == xy);
    RC_ASSERT(size(cm::choice(x, cm::choice(x, y))) == xy);
    RC_ASSERT(size(cm::choice(cm::choice(y, x), x)) == xy);
    RC_ASSERT(size(cm::choice(cm::choice(x, y), cm::choice(y, z))) ==
              size(cm::choice(cm::choice(x, y), z)));
    // Two choices with the same set of alternatives are equal in structure
    // inside another node too, so a choice of the two nodes is one node.
    const auto in_sequence_xy = cm::sequence(cm::choice(x, y), z);
    const auto in_sequence_yx = cm::sequence(cm::choice(y, x), z);
    RC_ASSERT(size(cm::choice(in_sequence_xy, in_sequence_yx)) ==
              size(in_sequence_xy));
    const auto in_repeat_xy = cm::repeat(cm::choice(x, y), occurrence{0, 3});
    const auto in_repeat_yx = cm::repeat(cm::choice(y, x), occurrence{0, 3});
    RC_ASSERT(size(cm::choice(in_repeat_xy, in_repeat_yx)) ==
              size(in_repeat_xy));
  }));
}

TEST_CASE("content_model law: a nested choice agrees with the reference "
          "matcher",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto rx = *gen_ref_expr();
    const auto ry = *gen_ref_expr();
    const auto rz = *gen_ref_expr();
    const auto meaning =
        ref_node(ref_kind::choice, ref_node(ref_kind::choice, rx, ry),
                 ref_node(ref_kind::choice, rz, rx));
    const auto model =
        content_model::choice(content_model::choice(build(rx), build(ry)),
                              content_model::choice(build(rz), build(rx)));
    const auto w = word_for(meaning);
    assert_same_language(model, model, meaning, w);
  }));
}

// -- Models of great depth ------------------------------------------------
//
// A schema with many particles in one group makes a model of great depth.
// No walk over a model may use one stack frame for each level.

namespace {

  constexpr std::size_t great_depth = 300'000;

  // ((a . a) . a) ... with `n` leaves.
  content_model
  left_deep_sequence(std::size_t n) {
    auto model = leaf_a(0);
    for (std::size_t i = 1; i < n; ++i)
      model = content_model::sequence(std::move(model), leaf_a(i));
    return model;
  }

  // (a . (a . (a ...))) with `n` leaves.
  content_model
  right_deep_sequence(std::size_t n) {
    auto model = leaf_a(n - 1);
    for (std::size_t i = n - 1; i > 0; --i)
      model = content_model::sequence(leaf_a(i - 1), std::move(model));
    return model;
  }

} // namespace

TEST_CASE("content_model: a left-deep model does not exhaust the stack",
          "[validation][deep]") {
  const auto model = left_deep_sequence(great_depth);
  CHECK(size(model) == 2 * great_depth - 1);
  CHECK(first_matches(model, name('a')) ==
        std::vector<content_model::leaf_id>{0});
  const auto rest = derive(model, name('a'));
  CHECK(size(rest) == 2 * great_depth - 3);
  CHECK_FALSE(nullable(rest));
  // Two separate builds are equal in structure: the choice merges them.
  CHECK(size(content_model::choice(model, left_deep_sequence(great_depth))) ==
        size(model));
}

TEST_CASE("content_model: a right-deep model does not exhaust the stack",
          "[validation][deep]") {
  const auto model = right_deep_sequence(great_depth);
  CHECK(size(model) == 2 * great_depth - 1);
  CHECK(first_matches(model, name('a')) ==
        std::vector<content_model::leaf_id>{0});
  CHECK(size(derive(model, name('a'))) == 2 * great_depth - 3);
  CHECK(size(content_model::choice(model, right_deep_sequence(great_depth))) ==
        size(model));
}

TEST_CASE("content_model: a deep model of choices and interleaves does not "
          "exhaust the stack",
          "[validation][deep]") {
  using cm = content_model;
  auto model = leaf_a(0);
  for (std::size_t i = 1; i < great_depth; ++i)
    model = cm::interleave(std::move(model),
                           cm::repeat(leaf_a(i), occurrence{0, 1}));
  CHECK(first_matches(model, name('a')).size() == great_depth);
  CHECK(nullable(derive(model, name('a'))));
}

// -- choice_of ------------------------------------------------------------

TEST_CASE("content_model: choice_of makes one set of alternatives",
          "[validation]") {
  using cm = content_model;
  const auto b = cm::leaf(name_test::exactly(name('b')), 1);
  const auto c = cm::leaf(name_test::exactly(name('c')), 2);
  CHECK(size(cm::choice_of({})) == size(cm::empty()));
  CHECK_FALSE(nullable(cm::choice_of({})));
  CHECK(size(cm::choice_of({b})) == size(b));
  CHECK(size(cm::choice_of({b, c, b, cm::empty(), cm::choice(c, b)})) ==
        size(cm::choice(b, c)));
  CHECK(accepts(cm::choice_of({leaf_a(), b, c}), word_of("c")));
  CHECK_FALSE(accepts(cm::choice_of({leaf_a(), b, c}), word_of("bc")));
}

TEST_CASE("content_model law: choice_of folds choice",
          "[validation][property]") {
  // The reference is the binary choice, one alternative at a time.
  CHECK(rc::check([] {
    const auto parts = *rc::gen::container<std::vector<ref_expr>>(
        *rc::gen::inRange<std::size_t>(0, 5), gen_ref_expr());
    std::vector<content_model> models;
    auto folded = content_model::empty();
    for (const auto& part : parts) {
      models.push_back(build(part));
      folded = content_model::choice(std::move(folded), models.back());
    }
    const auto all = content_model::choice_of(models);
    RC_ASSERT(size(all) == size(folded));
    const auto w = *gen_word();
    RC_ASSERT(accepts(all, w) == accepts(folded, w));
  }));
}

// Law: choice_of keeps the order of the first occurrence.
//   first_matches(choice_of(picks), x) is the list of the distinct ids of the
//   leaves that match x: first the leaves with an exact test, in the order of
//   their first occurrence in `picks`, and then the leaves with a wildcard,
//   in the order of their first occurrence.  An id that the first group has
//   is not listed again in the second group.  The law holds for more than
//   eight alternatives, with duplicates, and for the input in any order.
//   The reference below reads `picks` from the start, and does not use the
//   model.

namespace {

  struct pick {
    bool exact;
    char letter; // The name of an exact leaf.
    content_model::leaf_id id;

    bool
    operator==(const pick&) const = default;
  };

  // The pool: exact leaves with distinct ids, wildcards, and one exact leaf
  // and one wildcard with the id 20.
  std::vector<pick>
  pick_pool() {
    return {{true, 'a', 1},   {true, 'b', 2},  {true, 'c', 3},
            {true, 'd', 4},   {true, 'e', 5},  {false, '*', 10},
            {false, '*', 11}, {true, 'a', 20}, {false, '*', 20}};
  }

  content_model
  leaf_of(const pick& p) {
    return content_model::leaf(p.exact ? name_test::exactly(name(p.letter))
                                       : name_test::any_namespace(),
                               p.id);
  }

  bool
  contains_id(const std::vector<content_model::leaf_id>& ids,
              content_model::leaf_id id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  }

  // The ids that match the letter `x`, by the rule above.
  std::vector<content_model::leaf_id>
  reference_first_matches(const std::vector<pick>& picks, char x) {
    std::vector<content_model::leaf_id> ids;
    for (const auto& p : picks) {
      if (p.exact && p.letter == x && !contains_id(ids, p.id)) {
        ids.push_back(p.id);
      }
    }
    for (const auto& p : picks) {
      if (!p.exact && !contains_id(ids, p.id)) { ids.push_back(p.id); }
    }
    return ids;
  }

  std::vector<content_model>
  leaves_of(const std::vector<pick>& picks) {
    std::vector<content_model> leaves;
    for (const auto& p : picks) {
      leaves.push_back(leaf_of(p));
    }
    return leaves;
  }

  // The picks in an order that depends on random keys.
  rc::Gen<std::vector<pick>>
  gen_shuffled(std::vector<pick> picks) {
    return rc::gen::map(rc::gen::container<std::vector<std::size_t>>(
                            picks.size(), rc::gen::arbitrary<std::size_t>()),
                        [picks](const std::vector<std::size_t>& keys) {
                          std::vector<std::size_t> order(picks.size());
                          std::iota(order.begin(), order.end(), std::size_t{0});
                          std::stable_sort(order.begin(), order.end(),
                                           [&](std::size_t l, std::size_t r) {
                                             return keys[l] < keys[r];
                                           });
                          std::vector<pick> out;
                          for (const auto i : order) {
                            out.push_back(picks[i]);
                          }
                          return out;
                        });
  }

} // namespace

TEST_CASE("content_model law: choice_of lists the leaves in the order of their "
          "first occurrence",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto pool = pick_pool();
    const auto picks = *rc::gen::container<std::vector<pick>>(
        *rc::gen::inRange<std::size_t>(0, 25), rc::gen::elementOf(pool));
    const auto shuffled = *gen_shuffled(picks);
    const char x = *rc::gen::elementOf(std::string("abcde"));
    RC_CLASSIFY(picks.size() > 8, "more than 8 alternatives");
    RC_CLASSIFY(picks.size() <= 8, "8 alternatives or fewer");
    RC_CLASSIFY(std::count_if(picks.begin(), picks.end(),
                              [](const pick& p) { return p.id == 20; }) > 1,
                "the id 20 occurs two times or more");
    RC_CLASSIFY(shuffled != picks, "the shuffle changes the order");
    for (const auto* order : {&picks, &shuffled}) {
      const auto model = content_model::choice_of(leaves_of(*order));
      RC_ASSERT(first_matches(model, name(x)) ==
                reference_first_matches(*order, x));
    }
  }));
}

// -- A cap on the size of a derivative ------------------------------------

TEST_CASE("content_model: derive_bounded refuses a derivative above the cap",
          "[validation]") {
  using cm = content_model;
  // The counts have a gap, so the model is not one repeat.
  const auto model =
      cm::repeat(cm::repeat(leaf_a(), occurrence{3, 4}), occurrence{1, 1000});
  // After a few children, the derivative has several states.
  auto rest = model;
  for (int i = 0; i < 5; ++i)
    rest = derive(rest, name('a'));
  const auto exact = size(derive(rest, name('a')));
  REQUIRE(exact > 3);

  const auto fits = derive_bounded(rest, name('a'), exact);
  REQUIRE(fits.has_value());
  CHECK(size(*fits) == exact);
  CHECK_FALSE(derive_bounded(rest, name('a'), exact - 1).has_value());
  CHECK_FALSE(derive_bounded(rest, name('a'), 1).has_value());
  CHECK(derive_bounded(rest, name('a'), std::numeric_limits<std::size_t>::max())
            .has_value());
}

TEST_CASE("content_model law: derive_bounded is derive when the result fits",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto r = *gen_ref_expr();
    const auto [x, w] = split_word_for(r);
    const auto model = build(r);
    const auto exact = derive(model, x);
    const auto offset = *rc::gen::inRange<std::size_t>(0, 4);
    const auto cap_below = size(exact) > offset ? size(exact) - offset - 1 : 0;
    RC_LOG() << describe(r) << " on " << describe(word{x}) << "\n";
    const auto fits = derive_bounded(model, x, size(exact) + offset);
    RC_ASSERT(fits.has_value());
    RC_ASSERT(size(*fits) == size(exact));
    RC_ASSERT(accepts(*fits, w) == accepts(exact, w));
    // cap_below is always less than size(exact), because the size of a model
    // is at least one.
    RC_ASSERT(!derive_bounded(model, x, cap_below).has_value());
  }));
}

TEST_CASE("content_model: derive_through_bounded refuses a derivative above "
          "the cap",
          "[validation]") {
  using cm = content_model;
  // The counts have a gap, so the model is not one repeat.
  const auto model =
      cm::repeat(cm::repeat(leaf_a(7), occurrence{3, 4}), occurrence{1, 1000});
  auto rest = model;
  for (int i = 0; i < 5; ++i)
    rest = derive(rest, name('a'));
  const auto exact = size(derive_through(rest, name('a'), 7));
  REQUIRE(exact > 3);
  CHECK(derive_through_bounded(rest, name('a'), 7, exact).has_value());
  CHECK_FALSE(
      derive_through_bounded(rest, name('a'), 7, exact - 1).has_value());
}

// -- Derivative through one leaf ------------------------------------------

namespace {

  // True if no name of universe() starts a word of `model` and the empty
  // sequence does not match.  For the models of this file, that means
  // L(model) is empty.
  bool
  looks_empty(const content_model& model) {
    const auto names = universe();
    return !nullable(model) &&
           std::all_of(names.begin(), names.end(), [&](const qname& n) {
             return first_matches(model, n).empty();
           });
  }

} // namespace

TEST_CASE("content_model: derive_through consumes the name at one leaf only",
          "[validation]") {
  using cm = content_model;
  const auto element_branch =
      cm::sequence(cm::leaf(name_test::exactly(name('a')), 1),
                   cm::leaf(name_test::exactly(name('b')), 3));
  const auto wildcard_branch =
      cm::sequence(cm::leaf(name_test::any_namespace(), 2),
                   cm::leaf(name_test::exactly(name('c')), 4));
  const auto model = cm::choice(wildcard_branch, element_branch);

  CHECK(first_matches(model, name('a')) == std::vector<cm::leaf_id>{1, 2});
  CHECK(accepts(derive(model, name('a')), word_of("b")));
  CHECK(accepts(derive(model, name('a')), word_of("c")));

  const auto through_element = derive_through(model, name('a'), 1);
  CHECK(accepts(through_element, word_of("b")));
  CHECK_FALSE(accepts(through_element, word_of("c")));

  const auto through_wildcard = derive_through(model, name('a'), 2);
  CHECK(accepts(through_wildcard, word_of("c")));
  CHECK_FALSE(accepts(through_wildcard, word_of("b")));

  // An id that is not in first_matches gives empty().
  CHECK(size(derive_through(model, name('a'), 3)) == size(cm::empty()));
  CHECK_FALSE(nullable(derive_through(model, name('a'), 3)));
  CHECK(size(derive_through(model, name('a'), 99)) == size(cm::empty()));
  // The leaf with the id does not match the name.
  CHECK(size(derive_through(model, name('b'), 1)) == size(cm::empty()));
}

TEST_CASE("content_model law: derive is the choice of the derivatives through "
          "each first leaf",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto r = *gen_ref_expr();
    const auto [x, w] = split_word_for(r);
    const auto model = build(r);
    RC_LOG() << describe(r) << " on " << describe(word{x}) << " . "
             << describe(w) << "\n";
    const auto ids = first_matches(model, x);
    auto through_all = content_model::empty();
    for (const auto id : ids)
      through_all = content_model::choice(std::move(through_all),
                                          derive_through(model, x, id));
    RC_CLASSIFY(ids.size() > 1, "several leaves first");
    RC_CLASSIFY(accepts(through_all, w), "w accepted");
    RC_CLASSIFY(!accepts(through_all, w), "w rejected");
    RC_ASSERT(accepts(through_all, w) == accepts(derive(model, x), w));
    RC_ASSERT(accepts(through_all, w) ==
              ref_matches(r, concatenate(word{x}, w)));
    RC_ASSERT(nullable(through_all) == nullable(derive(model, x)));
  }));
}

TEST_CASE("content_model law: derive_through an id that cannot match first is "
          "empty",
          "[validation][property]") {
  CHECK(rc::check([] {
    std::size_t next = 1;
    const auto numbered = number_leaves(*gen_ref_expr(), next);
    const auto x = split_word_for(numbered).first;
    const auto model = build(numbered);
    RC_LOG() << describe(numbered) << " on " << describe(word{x}) << "\n";
    const auto first = ref_first_ids(numbered, x);
    for (std::size_t id = 0; id <= next + 1; ++id) {
      const bool can_match = first.count(id) != 0;
      RC_ASSERT(looks_empty(derive_through(model, x, id)) == !can_match);
    }
  }));
}

// -- first_match ------------------------------------------------------------

TEST_CASE("content_model: first_match gives the first id of first_matches",
          "[validation]") {
  using cm = content_model;
  using id = content_model::leaf_id;
  const auto a = cm::leaf(name_test::exactly(name('a')), 7);
  const auto any1 = cm::leaf(name_test::any_namespace(), 1);
  const auto any2 = cm::leaf(name_test::in_namespaces({""}), 2);
  // An element comes before a wildcard, although the wildcard is first in
  // the model.
  CHECK(first_match(cm::choice(any1, a), name('a')) == std::optional<id>{7});
  CHECK(first_match(cm::choice(any1, a), name('b')) == std::optional<id>{1});
  // Two elements: the first one in the model.
  const auto a_again = cm::leaf(name_test::exactly(name('a')), 8);
  CHECK(first_match(cm::choice(a, a_again), name('a')) == std::optional<id>{7});
  CHECK(first_match(cm::choice(a_again, a), name('a')) == std::optional<id>{8});
  // Inside a group, the order of the model.
  CHECK(first_match(cm::choice(any2, any1), name('a')) == std::optional<id>{2});
  CHECK(first_match(cm::choice(any1, any2), name('a')) == std::optional<id>{1});
  // A leaf that is behind a first part that can be empty.
  CHECK(first_match(cm::sequence(cm::repeat(any1, occurrence{0, 1}), a),
                    name('a')) == std::optional<id>{7});
  CHECK_FALSE(first_match(a, name('b')).has_value());
  CHECK_FALSE(first_match(cm::epsilon(), name('a')).has_value());
  CHECK_FALSE(first_match(cm::empty(), name('a')).has_value());
}

TEST_CASE("content_model law: first_match is the front of first_matches",
          "[validation][property]") {
  CHECK(rc::check([] {
    std::size_t next = 1;
    const auto plain = *gen_ref_expr();
    // With numbered leaves, each id names one leaf.  Without, several
    // leaves share an id.
    const auto r =
        *rc::gen::arbitrary<bool>() ? number_leaves(plain, next) : plain;
    const auto x = split_word_for(r).first;
    RC_LOG() << describe(r) << " on " << describe(word{x}) << "\n";
    const auto model = build(r);
    const auto ids = first_matches(model, x);
    const auto first = first_match(model, x);
    RC_CLASSIFY(ids.empty(), "no leaf matches");
    RC_CLASSIFY(ids.size() == 1, "one leaf matches");
    RC_CLASSIFY(ids.size() > 1, "several leaves match");
    RC_CLASSIFY(ids.size() > 1 && has_wildcard(r), "several, with a wildcard");
    RC_ASSERT(first.has_value() == !ids.empty());
    if (first) RC_ASSERT(*first == ids.front());
  }));
}

TEST_CASE("content_model: first_match works on a deep model",
          "[validation][deep]") {
  CHECK(first_match(left_deep_sequence(great_depth), name('a')) ==
        std::optional<content_model::leaf_id>{0});
  CHECK(first_match(right_deep_sequence(great_depth), name('a')) ==
        std::optional<content_model::leaf_id>{0});
}

// -- Overflow of counts and sizes ---------------------------------------------
//
// A count is a std::size_t.  The largest value stands for "unbounded", so a
// bounded count is less than that.  The merge of a repeat of a repeat
// multiplies counts, and the size adds sizes.  Neither may wrap.

namespace {

  constexpr std::size_t largest = std::numeric_limits<std::size_t>::max();

  // A number that holds the product of two counts.  The reference below uses
  // it, and not the code of the library.
  __extension__ typedef unsigned __int128 wide;
  constexpr wide infinity = wide{1} << 100;

  wide
  widen(std::size_t count) {
    return count == unbounded ? infinity : wide{count};
  }

  content_model
  nested_repeat(occurrence inner, occurrence outer) {
    return content_model::repeat(content_model::repeat(leaf_a(), inner), outer);
  }

  word
  a_times(std::size_t count) {
    return word(count, name('a'));
  }

  // True if the totals of k counts of `inner`, for k in `outer`, are one
  // interval of whole numbers.  The interval of k counts is [k*lo, k*hi].
  // The one for k + 1 starts at (k+1)*lo.  The two have no gap between them
  // when (k+1)*lo <= k*hi + 1.  The gap is the widest for the smallest k.
  bool
  ref_totals_join(occurrence inner, occurrence outer) {
    if (outer.min_occurs != outer.max_occurs) {
      const wide k = outer.min_occurs;
      const wide next_start = (k + 1) * inner.min_occurs;
      const wide end = inner.is_unbounded() ? (k == 0 ? wide{0} : infinity)
                                            : k * inner.max_occurs;
      return next_start <= end + 1;
    } else {
      return true;
    }
  }

  // The one repeat that equals a nested repeat: the totals join, the lowest
  // total is a count, and the highest total is a bounded count (less than
  // the value of "unbounded") or not bounded.
  std::optional<occurrence>
  ref_single_range(occurrence inner, occurrence outer) {
    const bool open = inner.is_unbounded() || outer.is_unbounded();
    const wide lowest = wide{outer.min_occurs} * inner.min_occurs;
    const wide highest =
        open ? infinity : wide{outer.max_occurs} * inner.max_occurs;
    if (ref_totals_join(inner, outer) && lowest <= largest &&
        (open || highest < largest)) {
      return occurrence{static_cast<std::size_t>(lowest),
                        open ? unbounded : static_cast<std::size_t>(highest)};
    } else {
      return std::nullopt;
    }
  }

  // True if `length` names are a word of the nested repeat: some number j of
  // groups, with outer.min <= j <= outer.max, has the totals [j*lo, j*hi]
  // that hold `length`.  So j must be at least length / hi (rounded up) and
  // at most length / lo (rounded down).  The upper bound of `inner` is at
  // least one.
  bool
  ref_nested_accepts(occurrence inner, occurrence outer, std::size_t length) {
    const wide fewest_groups =
        inner.is_unbounded()
            ? (length > 0 ? wide{1} : wide{0})
            : (wide{length} + inner.max_occurs - 1) / inner.max_occurs;
    const wide most_groups =
        inner.min_occurs == 0 ? infinity : wide{length} / inner.min_occurs;
    return std::max<wide>(outer.min_occurs, fewest_groups) <=
           std::min<wide>(widen(outer.max_occurs), most_groups);
  }

  // The size of the nested repeat of the leaf.  A repeat {1,1} is the body.
  std::size_t
  ref_nested_size(occurrence inner, occurrence outer) {
    const occurrence once{1, 1};
    if (inner == once) {
      return outer == once ? 1 : 2;
    } else if (outer == once) {
      return 2;
    } else {
      return ref_single_range(inner, outer) ? 2 : 3;
    }
  }

  // Bounds with the values where a product wraps: near 2^20, 2^32, 2^40,
  // and the largest count and its fractions.
  rc::Gen<std::size_t>
  gen_huge_bound() {
    return rc::gen::elementOf(std::vector<std::size_t>{
        0, 1, 2, 3, std::size_t{1} << 20, std::size_t{1} << 32,
        std::size_t{1} << 40, largest / 3, largest / 2, largest / 2 + 1,
        largest - 2, largest - 1});
  }

  // A range with bounds from gen_huge_bound().  The upper bound is at least
  // one, and it is often unbounded.
  rc::Gen<occurrence>
  gen_huge_range() {
    return rc::gen::apply(
        [](std::size_t x, std::size_t y, bool open) {
          return occurrence{std::min(x, y),
                            open ? unbounded
                                 : std::max({x, y, std::size_t{1}})};
        },
        gen_huge_bound(), gen_huge_bound(),
        rc::gen::weightedOneOf<bool>(
            {{1, rc::gen::just(true)}, {3, rc::gen::just(false)}}));
  }

} // namespace

TEST_CASE("content_model: a repeat of a repeat does not wrap a product of "
          "counts",
          "[validation]") {
  const auto half = largest / 2;
  const auto small = std::size_t{1} << 20;
  const auto big = std::size_t{1} << 40;

  // The product 3 * half is more than a count.  The two repeats stay.
  const auto too_big = nested_repeat({half, half}, {3, 3});
  CHECK(size(too_big) == 3);
  CHECK_FALSE(nullable(too_big));
  CHECK_FALSE(accepts(too_big, a_times(5)));

  // big * big is 2^80, which wraps to 0.  A repeat of {0, 0} would accept the
  // empty sequence.
  const auto square = nested_repeat({big, big}, {big, big});
  CHECK(size(square) == 3);
  CHECK_FALSE(nullable(square));
  CHECK_FALSE(accepts(square, word{}));

  // The totals join, the range is open, and the product of the lower bounds
  // (2^80) does not fit.  It would wrap to 0, and the model would accept the
  // empty sequence.
  const auto open_square = nested_repeat({big, 2 * big}, {big, unbounded});
  CHECK(size(open_square) == 3);
  CHECK_FALSE(nullable(open_square));
  CHECK_FALSE(accepts(open_square, word{}));

  // Counts that fit join into one repeat.
  CHECK(size(nested_repeat({small, small}, {small, small})) == 2);

  // The product of the lower bounds fits, and the product of the upper
  // bounds (2^70) does not.
  const auto upper_too_big =
      nested_repeat({1, big}, {std::size_t{1} << 30, std::size_t{1} << 30});
  CHECK(size(upper_too_big) == 3);
  CHECK_FALSE(accepts(upper_too_big, a_times(5)));

  // The width times the lower bound of `outer` is 2^71, which wraps to 0.
  // The totals still join, and the product of the lower bounds fits.
  const auto wide_inner = nested_repeat({small, small + (std::size_t{1} << 41)},
                                        {std::size_t{1} << 30, unbounded});
  CHECK(size(wide_inner) == 2);
  CHECK_FALSE(accepts(wide_inner, a_times(5)));

  // The lowest total is 0, so small words match, but the highest total does
  // not fit.
  const auto loose =
      nested_repeat({0, std::size_t{1} << 41},
                    {std::size_t{1} << 30, (std::size_t{1} << 30) + 5});
  CHECK(size(loose) == 3);
  for (std::size_t length = 0; length <= 5; ++length)
    CHECK(accepts(loose, a_times(length)));

  // 3 * (largest / 3) is the largest value, which means "unbounded".  A
  // bounded count must not become that value.
  const auto third = largest / 3;
  CHECK(size(nested_repeat({third, third}, {3, 3})) == 3);
}

TEST_CASE("content_model law: a repeat of a repeat with huge counts keeps its "
          "meaning",
          "[validation][property]") {
  // The reference uses a 128-bit number.  It decides if the nested repeat is
  // one repeat, and it counts the groups for a small word.
  CHECK(rc::check([] {
    const auto inner = *gen_huge_range();
    const auto outer = *gen_huge_range();
    const auto model = nested_repeat(inner, outer);
    const bool trivial = inner == occurrence{1, 1} || outer == occurrence{1, 1};
    const bool single = ref_single_range(inner, outer).has_value();
    RC_LOG() << "inner {" << inner.min_occurs << "," << inner.max_occurs
             << "} outer {" << outer.min_occurs << "," << outer.max_occurs
             << "}\n";
    RC_CLASSIFY(!trivial && single, "one repeat");
    RC_CLASSIFY(!trivial && !single, "two repeats");
    RC_CLASSIFY(!trivial && !single && ref_totals_join(inner, outer),
                "the totals join, but a bound does not fit");
    RC_CLASSIFY(trivial, "a repeat of {1,1}");
    RC_ASSERT(size(model) == ref_nested_size(inner, outer));
    for (std::size_t length = 0; length <= 6; ++length) {
      RC_ASSERT(accepts(model, a_times(length)) ==
                ref_nested_accepts(inner, outer, length));
    }
  }));
}

TEST_CASE("content_model: the size saturates at the largest size_t",
          "[validation]") {
  using cm = content_model;
  // m = (m . m) 70 times.  Both parts are one node, so this costs 70 nodes,
  // but the tree has more than 2^64 nodes.
  auto model = leaf_a();
  for (int i = 0; i < 70; ++i)
    model = cm::sequence(model, model);
  CHECK(size(model) == largest);
  CHECK(size(cm::sequence(model, leaf_a(1))) == largest);
  CHECK(size(cm::sequence(leaf_a(1), model)) == largest);
  CHECK(size(cm::interleave(model, leaf_a(1))) == largest);
  CHECK(size(cm::repeat(model, occurrence{2, 3})) == largest);
  CHECK(size(cm::choice(model, leaf_a(1))) == largest);
  // A derivative of this size is above each cap below the largest.
  CHECK_FALSE(derive_bounded(model, name('a'), largest - 1).has_value());
  CHECK_FALSE(derive_bounded(model, name('a'), 1000).has_value());
  const auto unlimited = derive_bounded(model, name('a'), largest);
  REQUIRE(unlimited.has_value());
  CHECK(size(*unlimited) == largest);
}

TEST_CASE("content_model law: the size of a doubled model saturates",
          "[validation][property]") {
  // The reference doubles in a 128-bit number and stops at the largest
  // size_t.
  CHECK(rc::check([] {
    using cm = content_model;
    const bool as_sequence = *rc::gen::arbitrary<bool>();
    // Half of the cases have 63 or more rounds, where the size saturates.
    const auto rounds = *rc::gen::oneOf(rc::gen::inRange<std::size_t>(0, 63),
                                        rc::gen::inRange<std::size_t>(63, 90));
    auto model = leaf_a();
    wide expected = 1;
    for (std::size_t i = 0; i < rounds; ++i) {
      model = as_sequence ? cm::sequence(model, model)
                          : cm::interleave(model, model);
      expected = std::min<wide>(largest, 2 * expected + 1);
    }
    RC_CLASSIFY(expected == largest, "saturated");
    RC_CLASSIFY(expected != largest, "not saturated");
    const auto capped = [](wide value) {
      return static_cast<std::size_t>(std::min<wide>(largest, value));
    };
    RC_ASSERT(size(model) == capped(expected));
    // A repeat adds one node, and a choice with one more leaf adds two.
    RC_ASSERT(size(cm::repeat(model, occurrence{2, 3})) ==
              capped(expected + 1));
    RC_ASSERT(size(cm::choice(model, leaf_a(1))) == capped(expected + 2));
  }));
}

TEST_CASE("content_model law: sequence and interleave add the sizes",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    const auto rx = *gen_ref_expr();
    const auto ry = *gen_ref_expr();
    const auto x = build(rx);
    const auto y = build(ry);
    // empty() and epsilon() are the models that simplify.  A model of size
    // one that can be empty is epsilon(): the other models of size one are
    // empty() and a leaf.
    const auto keeps = [](const ref_expr& r, const content_model& m) {
      return ref_nonempty(r) && !(nullable(m) && size(m) == 1);
    };
    const bool plain = keeps(rx, x) && keeps(ry, y);
    RC_LOG() << describe(rx) << "\n" << describe(ry) << "\n";
    RC_CLASSIFY(plain, "no simplification");
    RC_CLASSIFY(!plain, "an empty or epsilon part");
    if (plain) {
      RC_ASSERT(size(cm::sequence(x, y)) == size(x) + size(y) + 1);
      RC_ASSERT(size(cm::interleave(x, y)) == size(x) + size(y) + 1);
    }
  }));
}

// -- A choice of many alternatives
// -----------------------------------------------
//
// A choice of more than eight alternatives keeps an index of the alternatives
// in the order of their hash.  The hash of a leaf is made from its id and its
// kind of test.  So leaves with one id have one hash, and the index holds a
// group of leaves that only the comparison of the structure can tell apart.

namespace {

  qname
  pool_name(std::size_t i) {
    return qname{"urn:pool", "n" + std::to_string(i)};
  }

  // The leaf number i of a pool of distinct leaves.  With `one_id`, all
  // leaves have the id 0, so they have one hash and differ in the name only.
  content_model
  pool_leaf(std::size_t i, bool one_id) {
    return content_model::leaf(name_test::exactly(pool_name(i)),
                               one_id ? 0 : i);
  }

  std::vector<content_model>
  pool_leaves(const std::vector<std::size_t>& picks, bool one_id) {
    std::vector<content_model> leaves;
    for (const auto i : picks)
      leaves.push_back(pool_leaf(i, one_id));
    return leaves;
  }

  // The size of a choice of k different leaves: k leaves and k - 1 choices.
  // No leaf is empty(), which has the size one.
  std::size_t
  choice_size(std::size_t distinct) {
    return distinct == 0 ? 1 : 2 * distinct - 1;
  }

  std::vector<std::size_t>
  first_numbers(std::size_t count) {
    std::vector<std::size_t> numbers(count);
    for (std::size_t i = 0; i < count; ++i)
      numbers[i] = i;
    return numbers;
  }

  // The items in an order that random keys decide.
  template <class T>
  std::vector<T>
  shuffled(const std::vector<T>& items) {
    std::vector<std::pair<std::size_t, std::size_t>> keys;
    for (std::size_t i = 0; i < items.size(); ++i)
      keys.emplace_back(*rc::gen::inRange<std::size_t>(0, 1000), i);
    std::sort(keys.begin(), keys.end());
    std::vector<T> out;
    for (const auto& key : keys)
      out.push_back(items[key.second]);
    return out;
  }

} // namespace

TEST_CASE("content_model: a choice of many alternatives is a set",
          "[validation]") {
  using cm = content_model;
  using ids = std::vector<content_model::leaf_id>;
  for (const bool one_id : {false, true}) {
    for (const std::size_t n : std::vector<std::size_t>{9, 10, 17, 40}) {
      CAPTURE(one_id, n);
      const auto numbers = first_numbers(n);
      auto reversed = numbers;
      std::reverse(reversed.begin(), reversed.end());

      // Each leaf two times, as two separate nodes with one structure.
      auto doubled = pool_leaves(numbers, one_id);
      for (auto& leaf : pool_leaves(reversed, one_id))
        doubled.push_back(std::move(leaf));
      const auto big = cm::choice_of(doubled);
      CHECK(size(big) == choice_size(n));

      // Each leaf two times, next to each other.  The removal of a duplicate
      // moves the later alternatives, and the index must follow them.
      std::vector<std::size_t> pairs;
      for (std::size_t i = 0; i < n; ++i) {
        pairs.push_back(i);
        pairs.push_back(i);
      }
      const auto from_pairs = cm::choice_of(pool_leaves(pairs, one_id));
      CHECK(size(from_pairs) == choice_size(n));
      for (std::size_t i = 0; i < n; ++i)
        CHECK(size(cm::choice(from_pairs, pool_leaf(i, one_id))) ==
              size(from_pairs));
      CHECK(size(cm::choice(from_pairs, big)) == size(big));

      // The same set in another order, and as a choice of choices.
      const auto first_half = first_numbers(n / 2);
      std::vector<std::size_t> second_half;
      for (std::size_t i = n; i > n / 2; --i)
        second_half.push_back(i - 1);
      const auto halves =
          cm::choice(cm::choice_of(pool_leaves(first_half, one_id)),
                     cm::choice_of(pool_leaves(second_half, one_id)));
      CHECK(size(halves) == choice_size(n));
      CHECK(size(cm::choice(big, halves)) == choice_size(n));
      CHECK(size(cm::choice(halves, cm::choice_of(pool_leaves(
                                        reversed, one_id)))) == choice_size(n));

      // Each alternative is found, and the language is the union.
      for (std::size_t i = 0; i < n; ++i) {
        CHECK(size(cm::choice(big, pool_leaf(i, one_id))) == size(big));
        CHECK(accepts(big, word{pool_name(i)}));
        CHECK(first_matches(big, pool_name(i)) == ids{one_id ? 0 : i});
      }
      CHECK_FALSE(accepts(big, word{pool_name(n)}));
      CHECK_FALSE(accepts(big, word{pool_name(0), pool_name(1)}));
      CHECK_FALSE(nullable(big));

      // One more alternative, on the left or on the right.
      const auto grown = cm::choice(big, pool_leaf(n, one_id));
      CHECK(size(grown) == choice_size(n + 1));
      CHECK(size(cm::choice(pool_leaf(n, one_id), big)) == choice_size(n + 1));
      // The index finds the new alternative and the old ones.
      for (std::size_t i = 0; i <= n; ++i)
        CHECK(size(cm::choice(grown, pool_leaf(i, one_id))) == size(grown));
      CHECK(accepts(grown, word{pool_name(n)}));

      // One alternative at a time, from the first leaf.  The set passes the
      // size where the index starts.
      auto folded = cm::empty();
      for (std::size_t i = 0; i <= n; ++i)
        folded = cm::choice(std::move(folded), pool_leaf(i, one_id));
      CHECK(size(folded) == choice_size(n + 1));
      CHECK(size(cm::choice(folded, grown)) == size(grown));
    }
  }
}

TEST_CASE("content_model: the derivative of a choice of many alternatives",
          "[validation]") {
  using cm = content_model;
  for (const bool one_id : {false, true}) {
    CAPTURE(one_id);
    std::vector<cm> branches;
    for (std::size_t i = 0; i < 20; ++i)
      branches.push_back(cm::sequence(pool_leaf(i, one_id), leaf_a(100)));
    const auto model = cm::choice_of(branches);
    const auto rest = derive(model, pool_name(7));
    CHECK(accepts(rest, word_of("a")));
    CHECK_FALSE(accepts(rest, word_of("")));
    CHECK(size(rest) == size(leaf_a(100)));
    CHECK(size(derive(model, pool_name(20))) == size(cm::empty()));
    CHECK(accepts(model, word{pool_name(19), name('a')}));
    // Two branches with the same rest: the derivative is one alternative.
    std::vector<cm> same_rest;
    for (std::size_t i = 0; i < 12; ++i)
      same_rest.push_back(cm::sequence(
          cm::leaf(name_test::in_namespaces({"urn:pool"}), one_id ? 0 : i),
          leaf_a(100)));
    CHECK(size(derive(cm::choice_of(same_rest), pool_name(3))) ==
          size(leaf_a(100)));
  }
}

TEST_CASE("content_model law: choice_of makes a set, for any order and any "
          "duplicates",
          "[validation][property]") {
  CHECK(rc::check([] {
    using cm = content_model;
    using ids = std::vector<content_model::leaf_id>;
    const bool one_id = *rc::gen::arbitrary<bool>();
    const auto picks = *rc::gen::container<std::vector<std::size_t>>(
        *rc::gen::inRange<std::size_t>(0, 61),
        rc::gen::inRange<std::size_t>(0, 40));
    const std::set<std::size_t> distinct(picks.begin(), picks.end());
    const auto expected = choice_size(distinct.size());
    RC_CLASSIFY(distinct.size() > 8, "indexed set");
    RC_CLASSIFY(distinct.size() <= 8, "small set");
    RC_CLASSIFY(picks.size() > distinct.size(), "has duplicates");

    const auto set = cm::choice_of(pool_leaves(picks, one_id));
    RC_ASSERT(size(set) == expected);
    // The order does not change the structure.
    const auto again = cm::choice_of(pool_leaves(shuffled(picks), one_id));
    RC_ASSERT(size(again) == expected);
    RC_ASSERT(size(cm::choice(set, again)) == expected);
    // A choice of two choices.
    const auto cut = *rc::gen::inRange<std::size_t>(0, picks.size() + 1);
    const std::vector<std::size_t> head(
        picks.begin(), picks.begin() + static_cast<std::ptrdiff_t>(cut));
    const std::vector<std::size_t> tail(
        picks.begin() + static_cast<std::ptrdiff_t>(cut), picks.end());
    RC_ASSERT(size(cm::choice(cm::choice_of(pool_leaves(head, one_id)),
                              cm::choice_of(pool_leaves(tail, one_id)))) ==
              expected);
    // The left fold of choice() is the same set.
    auto folded = cm::empty();
    for (const auto i : picks)
      folded = cm::choice(std::move(folded), pool_leaf(i, one_id));
    RC_ASSERT(size(folded) == expected);
    RC_ASSERT(size(cm::choice(folded, set)) == expected);
    // One more leaf, on each side.
    const auto extra = *rc::gen::inRange<std::size_t>(0, 40);
    auto with_extra = distinct;
    with_extra.insert(extra);
    RC_ASSERT(size(cm::choice(set, pool_leaf(extra, one_id))) ==
              choice_size(with_extra.size()));
    RC_ASSERT(size(cm::choice(pool_leaf(extra, one_id), set)) ==
              choice_size(with_extra.size()));
    // Each alternative is found.
    for (const auto i : distinct)
      RC_ASSERT(first_matches(set, pool_name(i)) == ids{one_id ? 0 : i});
  }));
}

// -- Caps and the early stop
// -----------------------------------------------------

namespace {

  // A counter with a gap, (a{n1,m1}){n2,m2}: the derivative has several
  // alternatives, so a cap can stop the work before the last step.
  rc::Gen<ref_expr>
  gen_counter_model() {
    return rc::gen::map(rc::gen::pair(gen_range(), gen_range()),
                        [](std::pair<occurrence, occurrence> p) {
                          return ref_repeat(
                              ref_repeat(ref_leaf(ref_kind::element), p.first),
                              p.second);
                        });
  }

  rc::Gen<ref_expr>
  gen_deriving_model() {
    return rc::gen::weightedOneOf<ref_expr>(
        {{3, gen_ref_expr()}, {2, gen_counter_model()}});
  }

  // `bounded(cap)` is a capped derivative of which `exact` is the derivative
  // with no cap.  A cap refuses the derivative exactly when the cap is below
  // its size.  The caps are 0, 1, and the values next to the size.
  template <class Bounded>
  void
  assert_cap_law(const content_model& exact, Bounded bounded,
                 const word& rest) {
    const auto exact_size = size(exact);
    // Each call checks a cap that refuses (0, and one less than the size)
    // and a cap that allows (the size).  The random cap shows both outcomes
    // in the classes below.
    const auto random_cap =
        *rc::gen::inRange<std::size_t>(0, 2 * exact_size + 1);
    RC_CLASSIFY(random_cap < exact_size, "a random cap refuses");
    RC_CLASSIFY(random_cap >= exact_size, "a random cap allows");
    RC_CLASSIFY(exact_size > 3, "a derivative of more than 3 nodes");
    const std::vector<std::size_t> caps{
        0, 1, exact_size - 1, exact_size, exact_size + 1, random_cap};
    for (const auto cap : caps) {
      const auto got = bounded(cap);
      const bool fits = exact_size <= cap;
      RC_ASSERT(got.has_value() == fits);
      if (got) {
        RC_ASSERT(size(*got) == exact_size);
        RC_ASSERT(nullable(*got) == nullable(exact));
        RC_ASSERT(accepts(*got, rest) == accepts(exact, rest));
      }
    }
  }

} // namespace

TEST_CASE("content_model law: a cap refuses exactly the derivatives above it",
          "[validation][property]") {
  // The derivative is taken after 0 to k children, so that the model has
  // several alternatives.  The law is for derive_bounded() and for
  // derive_through_bounded() with each first leaf.
  CHECK(rc::check([] {
    const auto r = *gen_deriving_model();
    const auto w = word_for(r);
    const auto prefix = *rc::gen::inRange<std::size_t>(0, w.size() + 1);
    auto state = build(r);
    for (std::size_t i = 0; i < prefix; ++i)
      state = derive(state, w[i]);
    const auto x = prefix < w.size() ? w[prefix] : name(*gen_symbol());
    const auto rest =
        prefix + 1 < w.size() ? slice(w, prefix + 1, w.size()) : word{};
    RC_LOG() << describe(r) << " after " << prefix << " of " << describe(w)
             << ", then " << describe(word{x}) << "\n";
    RC_CLASSIFY(prefix > 0, "after some children");
    RC_CLASSIFY(size(state) > 3, "a state of more than 3 nodes");
    assert_cap_law(
        derive(state, x),
        [&](std::size_t cap) { return derive_bounded(state, x, cap); }, rest);
    for (const auto id : first_matches(state, x))
      assert_cap_law(
          derive_through(state, x, id),
          [&](std::size_t cap) {
            return derive_through_bounded(state, x, id, cap);
          },
          rest);
  }));
}

// -- The size of a derivative
// ------------------------------------------------------

namespace {

  // A count of the states that a derivative of (a{n1,m1}){n2,m2} can have
  // after `length` children.  A state is a pair: the number j of groups that
  // are complete, and the position p in the next group.  The position is at
  // most length, and at most m1 - 1.  A complete group has at least
  // max(n1, 1) children, so j * max(n1, 1) + p is at most length.
  std::size_t
  ref_counter_states(occurrence inner, std::size_t length) {
    const std::size_t group_min = std::max<std::size_t>(inner.min_occurs, 1);
    const std::size_t last_position =
        inner.is_unbounded()
            ? length
            : std::min(length, std::max<std::size_t>(inner.max_occurs, 1) - 1);
    std::size_t states = 0;
    for (std::size_t p = 0; p <= last_position; ++p)
      states += (length - p) / group_min + 1;
    return states;
  }

  // The nodes that one counter state needs at most.  The first bound was 7:
  // an alternative is a sequence of the rest of the inner repeat (at most 2
  // nodes) and the rest of the outer repeat (at most 3 nodes), and the choice
  // of k alternatives has k - 1 more nodes.  A measurement of the largest
  // derivative over 3 runs of 5000 random cases (inner and outer ranges, and
  // lengths up to 40) gave at most 3 nodes for each state.  So the bound is
  // 3, and the law fails when a derivative needs more nodes for a state.
  constexpr std::size_t nodes_per_state = 3;

} // namespace

TEST_CASE("content_model law: the derivative of a nested repeat has at most "
          "one alternative for each counter state",
          "[validation][property]") {
  CHECK(rc::check([] {
    const auto [inner, outer] = *gen_nested_ranges();
    const auto length = *rc::gen::inRange<std::size_t>(0, 41);
    const auto model = nested_repeat(inner, outer);
    const auto bound = nodes_per_state * ref_counter_states(inner, length);
    const auto seen = largest_derivative(model, a_times(length), bound);
    RC_LOG() << "inner {" << inner.min_occurs << "," << inner.max_occurs
             << "} outer {" << outer.min_occurs << "," << outer.max_occurs
             << "} length " << length << ": largest " << seen << ", bound "
             << bound << "\n";
    RC_CLASSIFY(size(model) > 2, "two repeats");
    RC_CLASSIFY(size(model) <= 2, "one repeat");
    RC_CLASSIFY(size(model) > 2 && seen > 10, "two repeats, several states");
    RC_ASSERT(seen <= bound);
    // One repeat keeps one counter: its derivative has no more nodes.
    if (size(model) <= 2) RC_ASSERT(seen <= 2);
  }));
}
