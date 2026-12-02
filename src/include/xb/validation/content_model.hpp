#pragma once

/// @file
/// The content-model algebra of the validator.
///
/// A content_model is a regular expression over element names.  It
/// describes which sequences of child elements a complex type permits.  The
/// validator does not build an automaton.  It uses Brzozowski derivatives:
/// derive(m, x) is the model that the rest of the children must match after
/// the child x.  The sequence of children is valid when the last derivative
/// is nullable.
///
/// Meaning.  L(m) is the set of element-name sequences that m matches:
///   - L(empty()) = {} and L(epsilon()) = {<>}
///   - L(leaf(t, id)) = {<x> : t.matches(x)}.  So L(element(x)) = {<x>}.
///   - L(sequence(a, b)) = the concatenations u·v with u in L(a), v in L(b)
///   - L(choice(a, b)) = L(a) union L(b)
///   - L(interleave(a, b)) = the shuffles of u in L(a) with v in L(b)
///   - L(repeat(a, {n, m})) = the concatenations of k members of L(a), for
///     n <= k <= m
/// The tests hold a direct, slow implementation of this meaning (ref_matches
/// in test/unit/validation_content_model_test.cpp of the xb source tree)
/// and compare each operation with it.
///
/// Laws (the same test file checks them):
///   - accepts(m, w) == (w is in L(m))
///   - nullable(m) == (<> is in L(m))
///   - accepts(derive(m, x), w) == (x·w is in L(m))
///   - choice and interleave are commutative; sequence, choice and
///     interleave are associative; sequence and interleave distribute over
///     choice.
///   - repeat(a, {n+1, k+1}) == sequence(a, repeat(a, {n, k})) and
///     sequence(repeat(a, {n1, k1}), repeat(a, {n2, k2})) ==
///     repeat(a, {n1+n2, k1+k2}), as languages.
///   - The constructors simplify: sequence and interleave with epsilon(),
///     choice with empty(), choice(m, m') with m' equal in structure to m,
///     and repeat(m, {1, 1}) give a model of the same size as m.  This keeps
///     each derivative small along a long sequence of children.
///
/// Choice is a set.  A choice node holds a flat set of alternatives: no
/// alternative is a choice, none is empty(), and no two are equal in
/// structure.  So choice is associative, commutative and idempotent in
/// structure, and not only in language:
///   - size(choice(a, b)) == size(choice(b, a))
///   - size(choice(choice(a, b), c)) == size(choice(a, choice(b, c)))
///   - size(choice(choice(a, b), choice(b, a))) == size(choice(a, b))
///   - choice_of({m1, ..., mk}) has the size of the left fold of choice().
/// Two choices are equal in structure when they have the same set of
/// alternatives, in any order.  The alternatives keep the order of their
/// first occurrence, because first_matches() reports the leaves in that
/// order.
/// The reason is the size of a derivative.  Each state of a counter is one
/// alternative of the derivative.  Two paths that reach the same state
/// make one alternative, so the number of alternatives is the number of
/// different states, and not the number of paths.  Before, nested bounded
/// repeats (a{1,1000}){1,1000} made a derivative of size 2^n after n
/// children.
///
/// The bound on the number of states.  Take (x{n1,m1}){n2,m2} after k
/// children x.  A state is a pair (j, p): j groups of the inner repeat are
/// complete, and p children are in the next group.  The derivative has at
/// most one alternative for each such pair:
///   - p is at most k, and p is at most m1 - 1 (the inner repeat is open when
///     m1 is unbounded, and then only p <= k holds);
///   - a complete group has at least max(n1, 1) children, so
///     j * max(n1, 1) + p <= k.
/// So the number of states is the sum, for p from 0 to min(k, m1 - 1), of
/// floor((k - p) / max(n1, 1)) + 1.  Two paths that reach one pair give one
/// alternative, because the choice is a set.  An alternative has the rest of
/// the inner repeat and the rest of the outer repeat.  The first bound for
/// the size of an alternative was 7 nodes: at most 2 for the inner rest,
/// at most 3 for the outer rest, one sequence node, and one choice node.  A
/// measurement of the largest derivative of random models (see
/// test/unit/validation_content_model_test.cpp in the xb source tree) gave
/// at most 3 nodes for each state, and the test uses this value.  The test is
/// the reference of the bound: it counts the pairs with a direct loop.
///
/// A repeat of a repeat.  (x{n1,m1}){n2,m2} is the sums of k counts of
/// {n1,m1}, for k from n2 to m2.  When these sums are one interval, the
/// constructor makes the one repeat x{n1*n2, m1*m2} (open when m1 or m2 is
/// unbounded).  The sums are one interval when (k + 1) * n1 <= k * m1 + 1
/// for k = n2, because this is the largest gap, or when n2 == m2.  Without
/// this, the derivative of (a{1,1000}){1,1000} has a state for each pair
/// of counters, about n^2 / 2 states after n children.  With a gap in the
/// counts, for example (a{3,4}){1,1000}, the model stays two repeats, and
/// the derivative has a number of states that grows with n.  The cap of
/// derive_bounded() protects the validator in this case.
///   - A product of counts never wraps.  The constructor makes the one repeat
///     only when the lowest total is a std::size_t, and the highest total is
///     less than the largest std::size_t (this value means "unbounded"), or
///     the range is open.  Else the model stays two repeats.
///   - The language does not change (the tests check it).
///   - size(repeat(repeat(x, r1), r2)) is the size of one repeat of x when
///     the counts join.
///
/// Size.  size(m) is the number of nodes of the tree that m stands for.
/// A choice of k alternatives counts as the k - 1 binary choices of a left
/// fold.  size() costs O(1): each node holds its size.  The size is the
/// measure of the work of one derivative.  The number saturates at the
/// largest std::size_t.
///   - size(sequence(a, b)) == size(a) + size(b) + 1, when no simplification
///     applies.  The same holds for interleave.
///
/// A cap on the size.  derive_bounded(m, x, k) is the fail-closed form of
/// derive(m, x):
///   - it returns derive(m, x) when size(derive(m, x)) <= k
///   - it returns no value when size(derive(m, x)) > k
/// It stops early, as soon as a part of the derivative is larger than k, so
/// that a model that grows very large does not use time and memory first.
/// The validator uses it to stop with an error ("The content model of this
/// element is too complex.") and not to run without a bound.
/// derive() keeps its meaning and has no cap.
///
/// Derivative through one leaf.  derive_through(m, x, id) is the derivative
/// of m by x that consumes x only at leaves with the id `id`:
///   - derive(m, x) is, as a language, the choice over the ids in
///     first_matches(m, x) of derive_through(m, x, id).
///   - derive_through(m, x, id) is empty() when `id` is not in
///     first_matches(m, x).
/// XSD 1.1 says that an element declaration wins over a wildcard.  The
/// validator takes the first id of first_matches(), and then follows the
/// content model through that leaf only.
///
/// Depth.  No operation uses a stack frame for each level of a model.  A
/// model of 10^6 nested sequences is valid input: derive(), first_matches(),
/// the comparison of two models, and the destruction of a model all use a
/// work list on the heap.
///
/// Hash.  Each node holds a hash of its structure, so that the comparison of
/// two different nodes is O(1) in most cases.  A hash of a leaf is made from
/// its id.  So the id should tell leaves apart.  (The test of a leaf has no
/// hash of its own.)  Many leaves with one id in one choice make the
/// removal of duplicates slow: O(k^2) for k such leaves.
///
/// Leaves.  A leaf has a name_test, so that it can be an element or a
/// wildcard, and a leaf id.  The id is the number that the caller gives to
/// the particle of the schema that the leaf stands for.  The model does
/// not use it, except to tell leaves apart.  first_matches() returns the
/// ids of the leaves that can match a child.  So the validator learns which
/// particle matched, and it can pick the declaration of that particle.
///   - first_matches(m, x) is empty exactly when no word that starts with x
///     is in L(m).
///   - Each id in first_matches(m, x) is the id of a leaf of m whose test
///     matches x.  An id is in the result one time.  A leaf is in the
///     result exactly when some word of L(m) starts with an element that
///     this leaf matches.
///   - A leaf with an exact test comes before a leaf with a wildcard.  (An
///     element declaration wins over a wildcard in XSD 1.1.)  The order
///     inside each group is the order of the leaves in the model.
/// The first match.  first_match(m, x) is the front of first_matches(m, x),
/// or no value when that list is empty.  The validator uses only this id, and
/// first_match() costs less: it keeps no list, and it stops at the first leaf
/// with an exact test.  first_matches() is for the error path.
///   - first_match(m, x) == first_matches(m, x).front(), when the list has
///     an id.
///   - first_match(m, x) has no value exactly when first_matches(m, x) is
///     empty.
/// A leaf whose test matches no name has the empty language.  leaf()
/// returns empty() for it, so that each model other than empty() has a
/// word in its language.
///
/// A repeat keeps its occurrence range as a counter, so
/// maxOccurs="1000000" costs one node and not one million.

#include <xb/occurrence.hpp>
#include <xb/qname.hpp>
#include <xb/validation/name_test.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace xb::validation {

  namespace detail {
    struct model_access;
  }

  class content_model {
  public:
    /// The number that a caller gives to a leaf.
    using leaf_id = std::size_t;

    /// Matches no sequence.
    static content_model
    empty();

    /// Matches only the empty sequence.
    static content_model
    epsilon();

    /// Matches the one-element sequence `name`.  The same as
    /// leaf(name_test::exactly(name), 0).
    static content_model
    element(qname name);

    /// Matches a one-element sequence whose name `test` accepts.  `id` tells
    /// the caller which leaf matched (see first_matches()).
    static content_model
    leaf(name_test test, leaf_id id);

    /// Matches a sequence that matches `first`, followed by a sequence that
    /// matches `second`.
    static content_model
    sequence(content_model first, content_model second);

    /// Matches a sequence that matches `left` or `right`.
    static content_model
    choice(content_model left, content_model right);

    /// Matches a sequence that matches one of `alternatives`.  The same as
    /// the left fold of choice(), but it costs O(k log k) for k
    /// alternatives and not O(k^2).  No alternative: empty().
    static content_model
    choice_of(std::vector<content_model> alternatives);

    /// Matches a sequence that divides into two subsequences, not
    /// necessarily contiguous, that match `left` and `right`.  This is the
    /// meaning of an XSD 1.1 `xs:all` group.
    static content_model
    interleave(content_model left, content_model right);

    /// Matches `range.min_occurs` to `range.max_occurs` consecutive
    /// sequences that each match `body`.
    /// @throws std::invalid_argument if `range.min_occurs` is more than
    ///         `range.max_occurs`.
    static content_model
    repeat(content_model body, occurrence range);

    // The one door to the private representation.  The queries below (nullable,
    // derive, size, first_matches, ...) are free functions that use it.
    friend struct detail::model_access;

  private:
    enum class kind : unsigned char;
    struct leaf_data;
    struct node;

    explicit content_model(std::shared_ptr<const node> n);

    bool
    is(kind k) const;

    std::shared_ptr<const node> node_;
  };

  /// True if `model` matches the empty sequence.
  bool
  nullable(const content_model& model);

  /// The model that the rest of a sequence must match after its first
  /// element `name`.
  content_model
  derive(const content_model& model, const qname& name);

  /// The same as derive(), with a cap: no value when the size of the
  /// derivative is more than `max_size`.  See "A cap on the size" above.
  std::optional<content_model>
  derive_bounded(const content_model& model, const qname& name,
                 std::size_t max_size);

  /// The derivative of `model` by `name` that consumes `name` only at leaves
  /// with the id `id`.  See "Derivative through one leaf" above.
  content_model
  derive_through(const content_model& model, const qname& name,
                 content_model::leaf_id id);

  /// derive_through() with the cap of derive_bounded().
  std::optional<content_model>
  derive_through_bounded(const content_model& model, const qname& name,
                         content_model::leaf_id id, std::size_t max_size);

  /// The number of nodes in `model`.  A measure of the work that one
  /// derivative costs.  O(1).
  std::size_t
  size(const content_model& model);

  /// The ids of the leaves in the first position of `model` whose test
  /// matches `name`, with no id two times.  The leaves with an exact test
  /// come before the leaves with a wildcard.
  std::vector<content_model::leaf_id>
  first_matches(const content_model& model, const qname& name);

  /// The first id of first_matches(), or no value when that list is empty.
  /// It does not make the list: it stops at the first leaf with an exact
  /// test.  See "The first match" above.
  std::optional<content_model::leaf_id>
  first_match(const content_model& model, const qname& name);

  /// True if `model` matches the sequence `names`.
  bool
  accepts(const content_model& model, std::span<const qname> names);

} // namespace xb::validation
