// Tests for xb::validation::content_model.
//
// The example tests state the meaning of each constructor.  The property
// tests state the laws of the algebra.  Each law compares the derivative
// matcher with ref_matches(), a backtracking matcher that follows the
// meaning of each constructor directly (see the file comment of
// content_model.hpp).  ref_matches() is the specification.  It is slow, so
// it stays in the tests, and the words that it sees are short.

#include <xb/validation/content_model.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using xb::occurrence;
using xb::qname;
using xb::unbounded;
using xb::validation::content_model;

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
  // A lower-case letter is a name in no namespace.  An upper-case letter is
  // the same local name in the namespace "urn:n", so that some near misses
  // differ only in the namespace.

  using word = std::vector<qname>;

  qname
  name(char c) {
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

  struct ref_expr {
    ref_kind kind = ref_kind::empty;
    char symbol = 'a';
    std::vector<ref_expr> children;
    occurrence range;
  };

  ref_expr
  ref_leaf(ref_kind kind, char symbol = 'a') {
    return ref_expr{kind, symbol, {}, {}};
  }

  ref_expr
  ref_node(ref_kind kind, ref_expr left, ref_expr right) {
    return ref_expr{kind, 'a', {std::move(left), std::move(right)}, {}};
  }

  ref_expr
  ref_repeat(ref_expr body, occurrence range) {
    return ref_expr{ref_kind::repeat, 'a', {std::move(body)}, range};
  }

  std::string
  describe(const ref_expr& r) {
    switch (r.kind) {
      case ref_kind::empty:
        return "empty";
      case ref_kind::epsilon:
        return "epsilon";
      case ref_kind::element:
        return std::string(1, r.symbol);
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

  content_model
  build(const ref_expr& r) {
    switch (r.kind) {
      case ref_kind::empty:
        return content_model::empty();
      case ref_kind::epsilon:
        return content_model::epsilon();
      case ref_kind::element:
        return content_model::element(name(r.symbol));
      case ref_kind::sequence:
        return content_model::sequence(build(r.children[0]),
                                       build(r.children[1]));
      case ref_kind::choice:
        return content_model::choice(build(r.children[0]),
                                     build(r.children[1]));
      case ref_kind::interleave:
        return content_model::interleave(build(r.children[0]),
                                         build(r.children[1]));
      case ref_kind::repeat:
        return content_model::repeat(build(r.children[0]), r.range);
    }
    return content_model::empty();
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
        return w.size() == 1 && w[0] == name(r.symbol);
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

  constexpr const char* alphabet = "abcAB";

  // The longest word that a property gives to ref_matches(), whose cost is
  // exponential in the length.
  constexpr std::size_t longest_word = 8;

  rc::Gen<char>
  gen_symbol() {
    return rc::gen::elementOf(std::string(alphabet));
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
         {8, rc::gen::map(gen_symbol(), [](char c) {
            return ref_leaf(ref_kind::element, c);
          })}});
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
        return word{name(r.symbol)};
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

    const auto range = *gen_range();
    RC_ASSERT(size(cm::repeat(build(r), occurrence{0, 0})) == one);
    RC_ASSERT(size(cm::repeat(cm::epsilon(), range)) == one);
    RC_ASSERT(size(cm::repeat(cm::empty(), range)) == one);
  }));
}
