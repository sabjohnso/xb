#include "table_stream.hpp"
#include <xb/validation/content_model.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_set>
#include <utility>

// The file has these parts, from the most general to the most detailed
// inside each part:
//   1. Counts and hashes: small functions on numbers.
//   2. The node: its data and one factory for each shape.
//   3. model_access: the one door to the private node.
//   4. Units that work on nodes.  Each is one job:
//        structure     equality in structure
//        choice_set    a choice as a set of alternatives
//        release       the destruction of a deep node
//        deriver       the derivative
//        first_position  the leaves that can match first
//   5. The constructors and the queries of content_model.

namespace xb::validation {

  // -- 1. Counts and hashes -------------------------------------------------

  namespace {

    // A node of more levels than this frees its children with a work list.
    // A smaller node frees them by recursion, which is not deep.
    constexpr std::uint32_t recursion_limit = 128;

    constexpr std::size_t largest_count =
        std::numeric_limits<std::size_t>::max();

    // A hash of two numbers.  It is not for security.  It only has to
    // spread the nodes, so that two different nodes seldom have one hash.
    std::uint64_t
    mix(std::uint64_t seed, std::uint64_t value) {
      std::uint64_t x =
          seed ^ (value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2));
      x ^= x >> 30;
      x *= 0xbf58476d1ce4e5b9ULL;
      x ^= x >> 27;
      x *= 0x94d049bb133111ebULL;
      x ^= x >> 31;
      return x;
    }

    std::size_t
    saturating_add(std::size_t x, std::size_t y) {
      const std::size_t room = largest_count - x;
      return y < room ? x + y : largest_count;
    }

    // True if x{inner}{outer} allows the counts of one interval.  The counts
    // are the sums of k counts of `inner`, for k in `outer`.  The step from
    // k to k + 1 leaves no gap when
    //   (k + 1) * inner.min <= k * inner.max + 1.
    // The gap is the largest for the smallest k, so it is enough to test
    // k = outer.min.  With one k (outer.min == outer.max), there is no step.
    bool
    counts_join(occurrence inner, occurrence outer) {
      if (outer.min_occurs == outer.max_occurs) {
        return true;
      } else if (inner.is_unbounded()) {
        return outer.min_occurs >= 1 || inner.min_occurs <= 1;
      } else {
        const std::size_t width = inner.max_occurs - inner.min_occurs;
        const bool product_is_huge =
            width != 0 && outer.min_occurs > (largest_count - 1) / width;
        return product_is_huge ||
               inner.min_occurs <= outer.min_occurs * width + 1;
      }
    }

    // True if the product of two counts is a number of std::size_t.
    bool
    product_fits(std::size_t x, std::size_t y) {
      return x == 0 || y <= largest_count / x;
    }

    // True if the product of two counts is a bounded upper limit.  The
    // largest std::size_t is the value of `unbounded`, so a bounded limit is
    // less than it.
    bool
    bounded_product_fits(std::size_t x, std::size_t y) {
      return x == 0 || y <= (largest_count - 1) / x;
    }

    // The range r with x{inner}{outer} == x{r}, when there is one that this
    // function knows: the counts join, and no product overflows.
    std::optional<occurrence>
    joined_range(occurrence inner, occurrence outer) {
      const bool open = inner.is_unbounded() || outer.is_unbounded();
      if (counts_join(inner, outer) &&
          product_fits(outer.min_occurs, inner.min_occurs) &&
          (open || bounded_product_fits(outer.max_occurs, inner.max_occurs))) {
        return occurrence{outer.min_occurs * inner.min_occurs,
                          open ? unbounded
                               : outer.max_occurs * inner.max_occurs};
      } else {
        return std::nullopt;
      }
    }

    occurrence
    one_fewer(occurrence range) {
      return occurrence{range.min_occurs == 0 ? 0 : range.min_occurs - 1,
                        range.is_unbounded() ? unbounded
                                             : range.max_occurs - 1};
    }

  } // namespace

  // -- 2. The node ------------------------------------------------------------
  //
  // Each node is immutable, so nodes are shared between models and their
  // derivatives.  A node holds these values, which its factory calculates
  // one time from the children:
  //   - nullable, which the derivative of a sequence asks for at each step
  //   - size, the number of nodes of the tree that the node stands for
  //   - depth, the number of levels below the node
  //   - hash, a hash of the structure.  Two nodes with a different hash are
  //     different.  The hash of a choice does not depend on the order of the
  //     alternatives.
  // The node holds data and makes nodes.  The units of part 4 work on it.

  enum class content_model::kind : unsigned char {
    empty,
    epsilon,
    leaf,
    sequence,
    choice,
    interleave,
    repeat
  };

  // The data of a leaf.  Only a leaf node holds it, so that a node of
  // another shape, which a derivative creates often, stays small.
  struct content_model::leaf_data {
    name_test test;
    leaf_id id;

    bool
    operator==(const leaf_data&) const = default;
  };

  struct content_model::node {
    using pointer = std::shared_ptr<const node>;

    content_model::kind shape = content_model::kind::empty;
    bool nullable = false;
    std::shared_ptr<const leaf_data> leaf_info; // leaf
    pointer left;     // sequence, interleave, repeat (the body)
    pointer right;    // sequence, interleave
    occurrence range; // repeat
    // choice: the alternatives, in the order of the first occurrence.
    std::vector<pointer> alts;
    // choice with many alternatives: the indices into `alts`, in the order
    // of the hash of the alternative, so that a search is O(log k).
    std::unique_ptr<const std::vector<std::uint32_t>> index;
    std::uint64_t hash = 0;
    std::size_t size = 1;
    std::uint32_t depth = 1;

    node() = default;
    node(const node&) = delete;
    node&
    operator=(const node&) = delete;
    ~node();

    // -- Factories: one per shape, so that no caller fills fields by
    //    position.

    static pointer
    atom(content_model::kind k, bool is_nullable) {
      auto n = std::make_shared<node>();
      n->shape = k;
      n->nullable = is_nullable;
      n->hash = mix(seed(k), 0);
      return n;
    }

    static pointer
    leaf(name_test leaf_test, leaf_id leaf_number) {
      auto n = std::make_shared<node>();
      n->shape = kind::leaf;
      n->hash =
          mix(mix(seed(kind::leaf), leaf_number), leaf_test.is_exact() ? 1 : 0);
      n->leaf_info =
          std::make_shared<const leaf_data>(std::move(leaf_test), leaf_number);
      return n;
    }

    static pointer
    binary(content_model::kind k, bool is_nullable, pointer l, pointer r) {
      auto n = std::make_shared<node>();
      n->shape = k;
      n->nullable = is_nullable;
      n->hash = mix(mix(seed(k), l->hash), r->hash);
      n->size = saturating_add(saturating_add(1, l->size), r->size);
      n->depth = std::max(l->depth, r->depth) + 1;
      n->left = std::move(l);
      n->right = std::move(r);
      return n;
    }

    static pointer
    repeat(pointer body, occurrence counts) {
      auto n = std::make_shared<node>();
      n->shape = kind::repeat;
      n->nullable = counts.min_occurs == 0 || body->nullable;
      n->hash = mix(mix(mix(seed(kind::repeat), body->hash), counts.min_occurs),
                    counts.max_occurs);
      n->size = saturating_add(1, body->size);
      n->depth = body->depth + 1;
      n->left = std::move(body);
      n->range = counts;
      return n;
    }

    // A choice of the distinct alternatives `alts` (at least two, none a
    // choice, none empty) with the index `by_hash`.  The index is empty for
    // a small set.
    static pointer
    choice(std::vector<pointer> alts, std::vector<std::uint32_t> by_hash) {
      auto n = std::make_shared<node>();
      n->shape = kind::choice;
      std::uint64_t sum = 0;
      std::size_t total = alts.size() - 1;
      std::uint32_t deepest = 0;
      for (const auto& a : alts) {
        sum += a->hash;
        total = saturating_add(total, a->size);
        deepest = std::max(deepest, a->depth);
        n->nullable = n->nullable || a->nullable;
      }
      n->hash = mix(mix(seed(kind::choice), sum), alts.size());
      n->size = total;
      n->depth = deepest + 1;
      n->alts = std::move(alts);
      if (!by_hash.empty())
        n->index = std::make_unique<const std::vector<std::uint32_t>>(
            std::move(by_hash));
      return n;
    }

    static std::uint64_t
    seed(content_model::kind k) {
      return static_cast<std::uint64_t>(k) + 1;
    }
  };

  // -- 3. model_access
  // ---------------------------------------------------------
  //
  // The one friend of content_model.  The units below and the queries of
  // part 5 reach the private node through it, and through nothing else.

  namespace detail {

    struct model_access {
      using node = content_model::node;
      using kind = content_model::kind;
      using pointer = node::pointer;

      static const pointer&
      root(const content_model& model) {
        return model.node_;
      }

      // Moves the node out of `model`.  The model is empty afterwards.
      static pointer
      take(content_model& model) {
        return std::move(model.node_);
      }

      static content_model
      wrap(pointer n) {
        return content_model(std::move(n));
      }
    };

  } // namespace detail

  // -- 4. Units that work on nodes
  // ---------------------------------------------

  namespace {

    using access = detail::model_access;
    using node = access::node;
    using kind = access::kind;
    using pointer = access::pointer;
    using leaf_id = content_model::leaf_id;

    // -- Equality in structure.  A choice is equal to a choice with the same
    //    set of alternatives.  The work list is on the heap: the models can
    //    be deep.  The members are defined after choice_set, which this unit
    //    and choice_set use both.

    struct structure {
      static bool
      same(const node& x, const node& y);

    private:
      using pair_list = std::vector<std::pair<const node*, const node*>>;

      // Compares one pair.  Pairs of children go to `pending`.
      static bool
      same_here(const node& x, const node& y, pair_list& pending);

      static bool
      same_alternatives(const node& x, const node& y, pair_list& pending);

      // True if `set` can have a member equal to `a`.  When the hash finds
      // exactly one candidate, the pair goes to `pending`.  More than one
      // candidate means a collision of the hash, and then the answer comes
      // here.
      static bool
      pair_with_member(const node& set, const node& a, pair_list& pending);
    };

    // -- A choice as a set of alternatives: flat (no alternative is a
    //    choice), with no empty() and no duplicate.  A set of more than
    //    small_set alternatives has an index of the hashes.

    struct choice_set {
      // A choice with at most this many alternatives has no index: a search
      // looks at each alternative, which is as fast as a search in an index.
      static constexpr std::size_t small_set = 8;

      // The model of the choice of `parts`.  The common case of a derivative
      // has no more than one part that is not empty(): then the part is the
      // answer.
      static pointer
      of(const std::vector<pointer>& parts) {
        const auto is_live = [](const pointer& p) {
          return p->shape != kind::empty;
        };
        const auto live = std::count_if(parts.begin(), parts.end(), is_live);
        if (live > 1) {
          return of_several(parts);
        } else if (live == 1) {
          return *std::find_if(parts.begin(), parts.end(), is_live);
        } else {
          return empty_node();
        }
      }

      // The choice of two models, none of them empty().  A choice of many
      // alternatives with one more alternative costs O(k), and not
      // O(k log k).
      static pointer
      merge(const pointer& first, const pointer& second) {
        if (first == second) {
          return first;
        } else if (first->shape == kind::choice &&
                   second->shape != kind::choice) {
          return with_alternative(first, second);
        } else if (first->shape != kind::choice &&
                   second->shape != kind::choice) {
          return pair_of(first, second);
        } else {
          return of(std::vector<pointer>{first, second});
        }
      }

      static bool
      contains(const node& set, const node& x) {
        return for_each_candidate(set, x.hash, [&](const node& candidate) {
          return structure::same(x, candidate);
        });
      }

      // Calls `visit` for each alternative of `set` with the hash `h`, until
      // one call returns true.  Returns true if one did.  A large set has an
      // index.  A small set has none, and each alternative is tested.
      template <class Visit>
      static bool
      for_each_candidate(const node& set, std::uint64_t h, Visit visit) {
        if (!set.index) {
          return std::any_of(
              set.alts.begin(), set.alts.end(),
              [&](const pointer& a) { return a->hash == h && visit(*a); });
        } else {
          const auto& by_hash = *set.index;
          const auto first =
              std::lower_bound(by_hash.begin(), by_hash.end(), h,
                               [&](std::uint32_t i, std::uint64_t value) {
                                 return set.alts[i]->hash < value;
                               });
          for (auto at = first; at != by_hash.end() && set.alts[*at]->hash == h;
               ++at)
            if (visit(*set.alts[*at])) return true;
          return false;
        }
      }

    private:
      static pointer
      empty_node() {
        return access::root(content_model::empty());
      }

      // At least two parts are not empty().
      static pointer
      of_several(const std::vector<pointer>& parts) {
        std::vector<pointer> flat;
        flat.reserve(parts.size());
        for (const auto& part : parts)
          append_flat(flat, part);
        auto by_hash = remove_duplicates(flat);
        return from_distinct(std::move(flat), std::move(by_hash));
      }

      static void
      append_flat(std::vector<pointer>& out, const pointer& part) {
        if (part->shape == kind::choice) {
          out.insert(out.end(), part->alts.begin(), part->alts.end());
        } else if (part->shape != kind::empty) {
          out.push_back(part);
        }
      }

      // The choice of the distinct alternatives `alts`, with the index
      // `by_hash` of them (empty for a small set).
      static pointer
      from_distinct(std::vector<pointer> alts,
                    std::vector<std::uint32_t> by_hash) {
        if (alts.empty()) {
          return empty_node();
        } else if (alts.size() == 1) {
          return std::move(alts.front());
        } else {
          return node::choice(std::move(alts), std::move(by_hash));
        }
      }

      // The choice of two models that are not choices.  This is the most
      // common case, so it makes no work list.
      static pointer
      pair_of(const pointer& first, const pointer& second) {
        if (first->hash == second->hash && structure::same(*first, *second))
          return first;
        else
          return node::choice(std::vector<pointer>{first, second}, {});
      }

      // `set` is a choice and `extra` is not.
      static pointer
      with_alternative(const pointer& set, const pointer& extra) {
        if (!contains(*set, *extra)) {
          auto alts = set->alts;
          if (set->index) {
            auto by_hash = *set->index;
            const auto at =
                std::upper_bound(by_hash.begin(), by_hash.end(), extra->hash,
                                 [&](std::uint64_t h, std::uint32_t i) {
                                   return h < alts[i]->hash;
                                 });
            by_hash.insert(at, static_cast<std::uint32_t>(alts.size()));
            alts.push_back(extra);
            return node::choice(std::move(alts), std::move(by_hash));
          } else {
            alts.push_back(extra);
            auto by_hash = index_for(alts);
            return node::choice(std::move(alts), std::move(by_hash));
          }
        } else {
          return set;
        }
      }

      static std::vector<std::uint32_t>
      index_for(const std::vector<pointer>& alts) {
        if (alts.size() > small_set)
          return order_by_hash(alts);
        else
          return {};
      }

      // The indices of `alts`, in the order of the hash.  Alternatives with
      // one hash stay in the order of `alts`.
      static std::vector<std::uint32_t>
      order_by_hash(const std::vector<pointer>& alts) {
        std::vector<std::uint32_t> order(alts.size());
        std::iota(order.begin(), order.end(), std::uint32_t{0});
        std::sort(
            order.begin(), order.end(), [&](std::uint32_t i, std::uint32_t j) {
              return std::pair(alts[i]->hash, i) < std::pair(alts[j]->hash, j);
            });
        return order;
      }

      // Removes each alternative that is equal in structure to an earlier
      // one.  Only alternatives with one hash are compared.  So when no two
      // have one hash, this makes no comparison.  Returns the index of the
      // alternatives that stay, so that the caller does not sort them a
      // second time.
      static std::vector<std::uint32_t>
      remove_duplicates(std::vector<pointer>& alts) {
        if (alts.size() <= small_set) {
          remove_duplicates_pairwise(alts);
          return {};
        } else {
          return remove_duplicates_sorted(alts);
        }
      }

      // For a few alternatives: compare each with the ones that stay.
      static void
      remove_duplicates_pairwise(std::vector<pointer>& alts) {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < alts.size(); ++i) {
          const auto first_kept = alts.begin();
          const auto last_kept =
              alts.begin() + static_cast<std::ptrdiff_t>(kept);
          const bool duplicate =
              std::any_of(first_kept, last_kept, [&](const pointer& earlier) {
                return earlier->hash == alts[i]->hash &&
                       structure::same(*earlier, *alts[i]);
              });
          if (!duplicate) {
            if (kept != i) alts[kept] = std::move(alts[i]);
            ++kept;
          }
        }
        alts.resize(kept);
      }

      static std::vector<std::uint32_t>
      remove_duplicates_sorted(std::vector<pointer>& alts) {
        auto order = order_by_hash(alts);
        std::vector<bool> dropped(alts.size(), false);
        bool any_dropped = false;
        std::size_t group = 0;
        while (group < order.size()) {
          std::size_t end = group + 1;
          while (end < order.size() &&
                 alts[order[end]]->hash == alts[order[group]]->hash)
            ++end;
          any_dropped = drop_equal_in_group(alts, order, group, end, dropped) ||
                        any_dropped;
          group = end;
        }
        if (any_dropped)
          return keep_undropped(alts, order, dropped);
        else
          return order;
      }

      static bool
      drop_equal_in_group(const std::vector<pointer>& alts,
                          const std::vector<std::uint32_t>& order,
                          std::size_t first, std::size_t last,
                          std::vector<bool>& dropped) {
        bool any_dropped = false;
        for (std::size_t i = first + 1; i < last; ++i) {
          for (std::size_t j = first; j < i; ++j) {
            if (!dropped[order[j]] &&
                structure::same(*alts[order[i]], *alts[order[j]])) {
              dropped[order[i]] = true;
              any_dropped = true;
              break;
            }
          }
        }
        return any_dropped;
      }

      // Removes the dropped alternatives from `alts`, and returns `order`
      // for the alternatives that stay: the same order of the hashes, with
      // the new positions.  The result is empty when a small set stays.
      static std::vector<std::uint32_t>
      keep_undropped(std::vector<pointer>& alts,
                     const std::vector<std::uint32_t>& order,
                     const std::vector<bool>& dropped) {
        std::vector<std::uint32_t> new_position(alts.size());
        std::uint32_t kept = 0;
        for (std::size_t i = 0; i < alts.size(); ++i) {
          if (!dropped[i]) {
            new_position[i] = kept;
            alts[kept++] = std::move(alts[i]);
          }
        }
        alts.resize(kept);
        std::vector<std::uint32_t> new_order;
        if (alts.size() > small_set) {
          new_order.reserve(alts.size());
          for (const auto old_position : order)
            if (!dropped[old_position])
              new_order.push_back(new_position[old_position]);
        }
        return new_order;
      }
    };

    bool
    structure::same(const node& x, const node& y) {
      if (&x == &y) {
        return true;
      } else if (x.hash != y.hash) {
        return false;
      } else {
        // The list stays empty (and makes no allocation) for two leaves.
        pair_list pending;
        if (!same_here(x, y, pending)) return false;
        while (!pending.empty()) {
          const auto [p, q] = pending.back();
          pending.pop_back();
          if (!same_here(*p, *q, pending)) return false;
        }
        return true;
      }
    }

    bool
    structure::same_here(const node& x, const node& y, pair_list& pending) {
      if (&x == &y) {
        return true;
      } else if (x.hash != y.hash || x.shape != y.shape || x.size != y.size ||
                 x.range != y.range) {
        return false;
      } else {
        switch (x.shape) {
          case kind::leaf:
            return *x.leaf_info == *y.leaf_info;
          case kind::choice:
            return same_alternatives(x, y, pending);
          case kind::sequence:
          case kind::interleave:
            pending.emplace_back(x.left.get(), y.left.get());
            pending.emplace_back(x.right.get(), y.right.get());
            return true;
          case kind::repeat:
            pending.emplace_back(x.left.get(), y.left.get());
            return true;
          case kind::empty:
          case kind::epsilon:
            return true;
        }
        return false;
      }
    }

    bool
    structure::same_alternatives(const node& x, const node& y,
                                 pair_list& pending) {
      return x.alts.size() == y.alts.size() &&
             std::all_of(x.alts.begin(), x.alts.end(), [&](const pointer& a) {
               return pair_with_member(y, *a, pending);
             });
    }

    bool
    structure::pair_with_member(const node& set, const node& a,
                                pair_list& pending) {
      std::size_t found = 0;
      const node* only = nullptr;
      choice_set::for_each_candidate(set, a.hash, [&](const node& candidate) {
        if (++found == 1) only = &candidate;
        return false;
      });
      if (found == 1) {
        pending.emplace_back(&a, only);
        return true;
      } else {
        return choice_set::contains(set, a);
      }
    }

    // -- Release.  A deep node frees its children with a work list, so that
    //    the destruction does not recurse one frame for each level.

    struct release {
      // Called by the destructor of a node of more levels than
      // recursion_limit.
      static void
      children(node& n) {
        std::vector<pointer> pending;
        detach(n, pending);
        while (!pending.empty()) {
          pointer next = std::move(pending.back());
          pending.pop_back();
          // The count is 1 only if this work list holds the last reference.
          // Then no other thread can reach the node, so the change is safe.
          if (next.use_count() == 1 && next->depth > recursion_limit)
            detach(const_cast<node&>(*next), pending);
        }
      }

    private:
      static void
      detach(node& n, std::vector<pointer>& into) {
        if (n.left) into.push_back(std::move(n.left));
        if (n.right) into.push_back(std::move(n.right));
        if (!n.alts.empty()) {
          into.insert(into.end(), std::make_move_iterator(n.alts.begin()),
                      std::make_move_iterator(n.alts.end()));
          n.alts.clear();
          n.index.reset();
        }
      }
    };

    // -- The derivative.  It uses a work list, so that the depth of the
    //    model does not limit it.  `tasks` holds the work to do: enter a node
    //    to derive it, or combine the derivatives of its children (they are
    //    the last items of `results`).  A task points to the pointer to its
    //    node, which the parent or the model holds.

    struct deriver {
      enum class step : unsigned char { enter, combine };

      struct task {
        const pointer* at;
        step what;
      };

      const qname& name;
      std::optional<leaf_id> only; // consume the name only at this leaf id
      std::size_t max_size;
      std::vector<task> tasks;
      std::vector<content_model> results;

      std::optional<content_model>
      run(const pointer& root) {
        // A start size that avoids the first few growths of the vectors.
        tasks.reserve(32);
        results.reserve(16);
        tasks.push_back({&root, step::enter});
        while (!tasks.empty()) {
          const task current = tasks.back();
          tasks.pop_back();
          if (current.what == step::enter) {
            enter(*current.at);
          } else {
            combine(*current.at);
            // Each result of a combination is part of the final result, or
            // it is empty().  So a result above the cap ends the work.
            if (size_of(results.back()) > max_size) return std::nullopt;
          }
        }
        // A model of one node has no combination, so the cap is checked
        // here too.
        if (size_of(results.back()) <= max_size)
          return std::move(results.back());
        else
          return std::nullopt;
      }

      static std::size_t
      size_of(const content_model& model) {
        return access::root(model)->size;
      }

      static bool
      is_empty(const content_model& model) {
        return access::root(model)->shape == kind::empty;
      }

      bool
      consumes(const node& leaf_node) const {
        return leaf_node.leaf_info->test.matches(name) &&
               (!only || *only == leaf_node.leaf_info->id);
      }

      content_model
      take() {
        auto last = std::move(results.back());
        results.pop_back();
        return last;
      }

      void
      enter(const pointer& p) {
        const node& n = *p;
        switch (n.shape) {
          case kind::empty:
          case kind::epsilon:
            results.push_back(content_model::empty());
            break;
          case kind::leaf:
            results.push_back(consumes(n) ? content_model::epsilon()
                                          : content_model::empty());
            break;
          case kind::sequence:
            tasks.push_back({&p, step::combine});
            if (n.left->nullable) tasks.push_back({&n.right, step::enter});
            tasks.push_back({&n.left, step::enter});
            break;
          case kind::choice:
            tasks.push_back({&p, step::combine});
            for (auto it = n.alts.rbegin(); it != n.alts.rend(); ++it)
              tasks.push_back({&*it, step::enter});
            break;
          case kind::interleave:
            tasks.push_back({&p, step::combine});
            tasks.push_back({&n.right, step::enter});
            tasks.push_back({&n.left, step::enter});
            break;
          case kind::repeat:
            tasks.push_back({&p, step::combine});
            tasks.push_back({&n.left, step::enter});
            break;
        }
      }

      // The derivative rules.
      //
      // For a repeat, body{n,m} = body · body{n-1,m-1} when m >= 1 (the
      // constructor turns m == 0 into epsilon).  The nullable branch of the
      // sequence rule adds nothing new here: its language is already in
      // derive(body) · body{n-1,m-1}.  When one_fewer() does not change the
      // range (for example {0, unbounded}), the rest is the model itself, so
      // the derivative shares it and allocates no new repeat node.  No test
      // can observe this: it changes the allocations only, not the language
      // or the size.
      void
      combine(const pointer& p) {
        const node& n = *p;
        switch (n.shape) {
          case kind::sequence:
            combine_sequence(n);
            break;
          case kind::choice:
            combine_choice(n);
            break;
          case kind::interleave:
            combine_interleave(n);
            break;
          case kind::repeat:
            combine_repeat(p);
            break;
          case kind::empty:
          case kind::epsilon:
          case kind::leaf:
            break;
        }
      }

      void
      combine_sequence(const node& n) {
        using cm = content_model;
        if (n.left->nullable) {
          auto second_derivative = take();
          auto first_derivative = take();
          results.push_back(cm::choice(
              cm::sequence(std::move(first_derivative), access::wrap(n.right)),
              std::move(second_derivative)));
        } else {
          auto first_derivative = take();
          results.push_back(
              cm::sequence(std::move(first_derivative), access::wrap(n.right)));
        }
      }

      void
      combine_interleave(const node& n) {
        using cm = content_model;
        auto right_derivative = take();
        auto left_derivative = take();
        results.push_back(cm::choice(
            cm::interleave(std::move(left_derivative), access::wrap(n.right)),
            cm::interleave(access::wrap(n.left), std::move(right_derivative))));
      }

      void
      combine_choice(const node& n) {
        const auto count = n.alts.size();
        std::vector<pointer> pieces;
        pieces.reserve(count);
        const auto first = results.end() - static_cast<std::ptrdiff_t>(count);
        for (auto it = first; it != results.end(); ++it)
          pieces.push_back(access::take(*it));
        results.erase(first, results.end());
        results.push_back(access::wrap(choice_set::of(pieces)));
      }

      void
      combine_repeat(const pointer& p) {
        using cm = content_model;
        const node& n = *p;
        auto body_derivative = take();
        if (!is_empty(body_derivative)) {
          const auto rest_range = one_fewer(n.range);
          cm rest = rest_range == n.range
                        ? access::wrap(p)
                        : cm::repeat(access::wrap(n.left), rest_range);
          results.push_back(
              cm::sequence(std::move(body_derivative), std::move(rest)));
        } else {
          results.push_back(cm::empty());
        }
      }
    };

    std::optional<content_model>
    derive_with(const content_model& model, const qname& name,
                std::optional<leaf_id> only, std::size_t max_size) {
      deriver work{name, only, max_size, {}, {}};
      return work.run(access::root(model));
    }

    // -- The leaves in first position.  A sequence has the first positions of
    //    its first part, and also those of its second part when the first
    //    part can be empty.  A choice, an interleave and a repeat have those
    //    of their parts.  Each model other than empty() has a word in its
    //    language, so each leaf of a first position is the first leaf of some
    //    word.

    struct first_position {
      // Calls `on_leaf(leaf_node)` for each leaf of a first position whose
      // test matches the optional name, in model order.  The walk stops
      // when `on_leaf` returns true.
      template <class OnLeaf>
      static void
      walk(const node& root, const qname* name, OnLeaf on_leaf) {
        std::vector<const node*> pending{&root};
        while (!pending.empty()) {
          const node& n = *pending.back();
          pending.pop_back();
          if (n.shape == kind::leaf) {
            if ((!name || n.leaf_info->test.matches(*name)) && on_leaf(n))
              return;
          } else {
            push_children(n, pending);
          }
        }
      }

    private:
      // Pushes the children in reverse order, so that the work list gives
      // the leaves in the order of the model.
      static void
      push_children(const node& n, std::vector<const node*>& pending) {
        switch (n.shape) {
          case kind::empty:
          case kind::epsilon:
          case kind::leaf:
            break;
          case kind::sequence:
            if (n.left->nullable) pending.push_back(n.right.get());
            pending.push_back(n.left.get());
            break;
          case kind::choice:
            for (auto it = n.alts.rbegin(); it != n.alts.rend(); ++it)
              pending.push_back(it->get());
            break;
          case kind::interleave:
            pending.push_back(n.right.get());
            pending.push_back(n.left.get());
            break;
          case kind::repeat:
            pending.push_back(n.left.get());
            break;
        }
      }
    };

    // The ids of `exact`, then those of `wildcard`, with no id two times.
    std::vector<leaf_id>
    ids_without_repeats(const std::vector<leaf_id>& exact,
                        const std::vector<leaf_id>& wildcard) {
      std::vector<leaf_id> ids;
      std::unordered_set<leaf_id> seen;
      for (const auto* list : {&exact, &wildcard})
        for (const auto id : *list)
          if (seen.insert(id).second) ids.push_back(id);
      return ids;
    }

  } // namespace

  content_model::node::~node() {
    if (depth > recursion_limit) release::children(*this);
  }

  // -- 5. Constructors and queries --------------------------------------------

  content_model::content_model(std::shared_ptr<const node> n)
      : node_(std::move(n)) {}

  bool
  content_model::is(kind k) const {
    return node_->shape == k;
  }

  // Each constructor applies the identities of the algebra, so that a
  // derivative does not keep dead branches and does not grow along a long
  // sequence of children.

  content_model
  content_model::empty() {
    static const auto n = node::atom(kind::empty, false);
    return content_model(n);
  }

  content_model
  content_model::epsilon() {
    static const auto n = node::atom(kind::epsilon, true);
    return content_model(n);
  }

  content_model
  content_model::element(qname name) {
    return leaf(name_test::exactly(std::move(name)), 0);
  }

  // A leaf that matches no name has the empty language, so it is empty().
  content_model
  content_model::leaf(name_test test, leaf_id id) {
    if (!test.matches_nothing())
      return content_model(node::leaf(std::move(test), id));
    else
      return empty();
  }

  content_model
  content_model::sequence(content_model first, content_model second) {
    if (first.is(kind::empty) || second.is(kind::empty)) return empty();
    if (first.is(kind::epsilon)) return second;
    if (second.is(kind::epsilon)) return first;
    const bool n = first.node_->nullable && second.node_->nullable;
    return content_model(node::binary(kind::sequence, n, std::move(first.node_),
                                      std::move(second.node_)));
  }

  content_model
  content_model::choice(content_model left, content_model right) {
    if (left.is(kind::empty)) return right;
    if (right.is(kind::empty)) return left;
    return content_model(choice_set::merge(left.node_, right.node_));
  }

  content_model
  content_model::choice_of(std::vector<content_model> alternatives) {
    std::vector<node::pointer> parts;
    parts.reserve(alternatives.size());
    for (auto& alternative : alternatives)
      parts.push_back(std::move(alternative.node_));
    return content_model(choice_set::of(parts));
  }

  content_model
  content_model::interleave(content_model left, content_model right) {
    if (left.is(kind::empty) || right.is(kind::empty)) return empty();
    if (left.is(kind::epsilon)) return right;
    if (right.is(kind::epsilon)) return left;
    const bool n = left.node_->nullable && right.node_->nullable;
    return content_model(node::binary(
        kind::interleave, n, std::move(left.node_), std::move(right.node_)));
  }

  content_model
  content_model::repeat(content_model body, occurrence range) {
    if (range.min_occurs <= range.max_occurs) {
      if (range.max_occurs == 0 || body.is(kind::epsilon)) return epsilon();
      if (body.is(kind::empty))
        return range.min_occurs == 0 ? epsilon() : empty();
      if (range.min_occurs == 1 && range.max_occurs == 1) return body;
      // (x{n1,m1}){n2,m2} is one repeat of x when the counts join.  Then a
      // derivative has one counter and not a pair of counters.
      if (body.is(kind::repeat)) {
        const auto joined = joined_range(body.node_->range, range);
        if (joined) return repeat(content_model(body.node_->left), *joined);
      }
      return content_model(node::repeat(std::move(body.node_), range));
    } else {
      throw std::invalid_argument(
          "content_model::repeat: min_occurs is more than max_occurs");
    }
  }

  bool
  nullable(const content_model& model) {
    return detail::model_access::root(model)->nullable;
  }

  content_model
  derive(const content_model& model, const qname& name) {
    // With no cap, the derivative always has a value.
    return *derive_with(model, name, std::nullopt,
                        std::numeric_limits<std::size_t>::max());
  }

  std::optional<content_model>
  derive_bounded(const content_model& model, const qname& name,
                 std::size_t max_size) {
    return derive_with(model, name, std::nullopt, max_size);
  }

  content_model
  derive_through(const content_model& model, const qname& name,
                 content_model::leaf_id id) {
    return *derive_with(model, name, id,
                        std::numeric_limits<std::size_t>::max());
  }

  std::optional<content_model>
  derive_through_bounded(const content_model& model, const qname& name,
                         content_model::leaf_id id, std::size_t max_size) {
    return derive_with(model, name, id, max_size);
  }

  std::size_t
  size(const content_model& model) {
    return detail::model_access::root(model)->size;
  }

  std::vector<content_model::leaf_id>
  first_leaves(const content_model& model) {
    std::vector<leaf_id> ids;
    std::unordered_set<leaf_id> seen;
    first_position::walk(*detail::model_access::root(model), nullptr,
                         [&](const node& leaf) {
                           const auto id = leaf.leaf_info->id;
                           if (seen.insert(id).second) ids.push_back(id);
                           return false;
                         });
    return ids;
  }

  std::vector<content_model::leaf_id>
  first_matches(const content_model& model, const qname& name) {
    std::vector<leaf_id> exact;
    std::vector<leaf_id> wildcard;
    first_position::walk(
        *detail::model_access::root(model), &name, [&](const node& leaf_node) {
          const auto id = leaf_node.leaf_info->id;
          (leaf_node.leaf_info->test.is_exact() ? exact : wildcard)
              .push_back(id);
          return false;
        });
    return ids_without_repeats(exact, wildcard);
  }

  // An exact leaf wins over a wildcard, so the walk stops at the first exact
  // leaf.  Before that, it keeps only the first wildcard.
  std::optional<content_model::leaf_id>
  first_match(const content_model& model, const qname& name) {
    std::optional<leaf_id> exact;
    std::optional<leaf_id> wildcard;
    first_position::walk(*detail::model_access::root(model), &name,
                         [&](const node& leaf_node) {
                           const auto id = leaf_node.leaf_info->id;
                           if (leaf_node.leaf_info->test.is_exact()) {
                             exact = id;
                             return true;
                           } else {
                             if (!wildcard) wildcard = id;
                             return false;
                           }
                         });
    return exact ? exact : wildcard;
  }

  bool
  accepts(const content_model& model, std::span<const qname> names) {
    auto rest = model;
    for (const auto& name : names)
      rest = derive(rest, name);
    return nullable(rest);
  }

} // namespace xb::validation

namespace xb::validation::detail {
  // Postorder keeps the table flat even for very deep content models.
  void
  table_stream::field(content_model& model) {
    using access = model_access;
    using shape = access::kind;
    using cm = content_model;
    std::vector<std::pair<access::pointer, bool>> pending;
    std::vector<cm> stack;
    if (!reading_) pending.emplace_back(access::root(model), false);
    auto pop = [&]() {
      if (stack.empty()) throw std::invalid_argument("Invalid grammar model");
      auto item = std::move(stack.back());
      stack.pop_back();
      return item;
    };
    for (;;) {
      access::pointer n;
      unsigned code = 0;
      if (!reading_ && !pending.empty()) {
        const auto [node, done] = pending.back();
        pending.pop_back();
        if (!done) {
          pending.emplace_back(node, true);
          if (node->right) pending.emplace_back(node->right, false);
          if (node->left) pending.emplace_back(node->left, false);
          for (auto it = node->alts.rbegin(); it != node->alts.rend(); ++it)
            pending.emplace_back(*it, false);
          continue;
        }
        n = node;
        code = static_cast<unsigned>(n->shape) + 1;
      }
      field(code);
      if (code == 0) break;
      switch (static_cast<shape>(code - 1)) {
        case shape::empty:
          if (reading_) stack.push_back(cm::empty());
          break;
        case shape::epsilon:
          if (reading_) stack.push_back(cm::epsilon());
          break;
        case shape::leaf: {
          auto test = n ? n->leaf_info->test : name_test::any_namespace();
          auto id = n ? n->leaf_info->id : 0;
          (*this)(test, id);
          if (reading_) stack.push_back(cm::leaf(std::move(test), id));
          break;
        }
        case shape::repeat: {
          auto r = n ? n->range : occurrence{};
          (*this)(r.min_occurs, r.max_occurs);
          if (reading_) stack.push_back(cm::repeat(pop(), r));
          break;
        }
        case shape::sequence:
        case shape::interleave:
          if (reading_) {
            auto b = pop();
            auto a = pop();
            stack.push_back(static_cast<shape>(code - 1) == shape::sequence
                                ? cm::sequence(a, b)
                                : cm::interleave(a, b));
          }
          break;
        case shape::choice: {
          auto count = n ? n->alts.size() : 0;
          field(count);
          if (reading_) {
            std::vector<cm> parts;
            while (count--)
              parts.push_back(pop());
            std::reverse(parts.begin(), parts.end());
            stack.push_back(cm::choice_of(std::move(parts)));
          }
          break;
        }
        default:
          throw std::invalid_argument("Unknown grammar model");
      }
    }
    if (reading_) model = pop();
  }
} // namespace xb::validation::detail
