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
///   - L(element(x)) = {<x>}
///   - L(sequence(a, b)) = the concatenations u·v with u in L(a), v in L(b)
///   - L(choice(a, b)) = L(a) union L(b)
///   - L(interleave(a, b)) = the shuffles of u in L(a) with v in L(b)
///   - L(repeat(a, {n, m})) = the concatenations of k members of L(a), for
///     n <= k <= m
/// The tests hold a direct, slow implementation of this meaning
/// (ref_matches in test/unit/validation_content_model_test.cpp) and
/// compare each operation with it.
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
/// A repeat keeps its occurrence range as a counter, so
/// maxOccurs="1000000" costs one node and not one million.

#include <xb/occurrence.hpp>
#include <xb/qname.hpp>

#include <cstddef>
#include <memory>
#include <span>

namespace xb::validation {

  class content_model {
  public:
    /// Matches no sequence.
    static content_model
    empty();

    /// Matches only the empty sequence.
    static content_model
    epsilon();

    /// Matches the one-element sequence `name`.
    static content_model
    element(qname name);

    /// Matches a sequence that matches `first`, followed by a sequence that
    /// matches `second`.
    static content_model
    sequence(content_model first, content_model second);

    /// Matches a sequence that matches `left` or `right`.
    static content_model
    choice(content_model left, content_model right);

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

    friend bool
    nullable(const content_model& model);

    friend content_model
    derive(const content_model& model, const qname& name);

    friend std::size_t
    size(const content_model& model);

  private:
    enum class kind : unsigned char;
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

  /// The number of nodes in `model`.  A measure of the work that one
  /// derivative costs.
  std::size_t
  size(const content_model& model);

  /// True if `model` matches the sequence `names`.
  bool
  accepts(const content_model& model, std::span<const qname> names);

} // namespace xb::validation
