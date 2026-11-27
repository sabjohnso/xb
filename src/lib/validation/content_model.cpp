#include <xb/validation/content_model.hpp>

#include <stdexcept>
#include <utility>

namespace xb::validation {

  // -- Representation -------------------------------------------------------
  //
  // Each node is immutable, so nodes are shared between models and their
  // derivatives.  A node caches its nullable() result, which the derivative
  // of a sequence asks for at each step.

  enum class content_model::kind : unsigned char {
    empty,
    epsilon,
    element,
    sequence,
    choice,
    interleave,
    repeat
  };

  struct content_model::node {
    using pointer = std::shared_ptr<const node>;

    content_model::kind shape = content_model::kind::empty;
    bool nullable = false;
    qname name;       // element
    pointer left;     // sequence, choice, interleave, repeat (the body)
    pointer right;    // sequence, choice, interleave
    occurrence range; // repeat

    // -- Factories: one per shape, so that no caller fills fields by
    //    position.

    static pointer
    leaf(content_model::kind k, bool is_nullable) {
      auto n = std::make_shared<node>();
      n->shape = k;
      n->nullable = is_nullable;
      return n;
    }

    static pointer
    element(qname element_name) {
      auto n = std::make_shared<node>();
      n->shape = kind::element;
      n->name = std::move(element_name);
      return n;
    }

    static pointer
    binary(content_model::kind k, bool is_nullable, pointer l, pointer r) {
      auto n = std::make_shared<node>();
      n->shape = k;
      n->nullable = is_nullable;
      n->left = std::move(l);
      n->right = std::move(r);
      return n;
    }

    static pointer
    repeat(pointer body, occurrence counts) {
      auto n = std::make_shared<node>();
      n->shape = kind::repeat;
      n->nullable = counts.min_occurs == 0 || body->nullable;
      n->left = std::move(body);
      n->range = counts;
      return n;
    }

    // -- Structure

    static bool
    same(const node& x, const node& y) {
      if (&x == &y) return true;
      if (x.shape != y.shape || x.name != y.name || x.range != y.range)
        return false;
      return same_child(x.left, y.left) && same_child(x.right, y.right);
    }

    static bool
    same_child(const pointer& x, const pointer& y) {
      if (x && y) return same(*x, *y);
      return x == y;
    }

    static std::size_t
    count(const node& n) {
      return 1 + (n.left ? count(*n.left) : 0) +
             (n.right ? count(*n.right) : 0);
    }
  };

  content_model::content_model(std::shared_ptr<const node> n)
      : node_(std::move(n)) {}

  bool
  content_model::is(kind k) const {
    return node_->shape == k;
  }

  namespace {

    occurrence
    one_fewer(occurrence range) {
      return occurrence{range.min_occurs == 0 ? 0 : range.min_occurs - 1,
                        range.is_unbounded() ? unbounded
                                             : range.max_occurs - 1};
    }

  } // namespace

  // -- Constructors ---------------------------------------------------------
  //
  // Each constructor applies the identities of the algebra, so that a
  // derivative does not keep dead branches and does not grow along a long
  // sequence of children.

  content_model
  content_model::empty() {
    static const auto n = node::leaf(kind::empty, false);
    return content_model(n);
  }

  content_model
  content_model::epsilon() {
    static const auto n = node::leaf(kind::epsilon, true);
    return content_model(n);
  }

  content_model
  content_model::element(qname name) {
    return content_model(node::element(std::move(name)));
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
    if (node::same(*left.node_, *right.node_)) return left;
    const bool n = left.node_->nullable || right.node_->nullable;
    return content_model(node::binary(kind::choice, n, std::move(left.node_),
                                      std::move(right.node_)));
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
      return content_model(node::repeat(std::move(body.node_), range));
    } else {
      throw std::invalid_argument(
          "content_model::repeat: min_occurs is more than max_occurs");
    }
  }

  // -- Queries --------------------------------------------------------------

  bool
  nullable(const content_model& model) {
    return model.node_->nullable;
  }

  // The derivative rules.
  //
  // For a repeat, body{n,m} = body · body{n-1,m-1} when m >= 1 (the
  // constructor turns m == 0 into epsilon).  The nullable branch of the
  // sequence rule adds nothing new here: its language is already in
  // derive(body) · body{n-1,m-1}.  When one_fewer() does not change the
  // range (for example {0, unbounded}), the rest is the model itself, so the
  // derivative shares it and allocates no new repeat node.  No test can
  // observe this: it changes the allocations only, not the language or the
  // size.
  content_model
  derive(const content_model& model, const qname& name) {
    using cm = content_model;
    using k = content_model::kind;
    const auto& n = *model.node_;
    switch (n.shape) {
      case k::empty:
      case k::epsilon:
        return cm::empty();
      case k::element:
        return n.name == name ? cm::epsilon() : cm::empty();
      case k::sequence: {
        const cm first(n.left);
        const cm second(n.right);
        auto through_first = cm::sequence(derive(first, name), second);
        if (nullable(first))
          return cm::choice(std::move(through_first), derive(second, name));
        else
          return through_first;
      }
      case k::choice:
        return cm::choice(derive(cm(n.left), name), derive(cm(n.right), name));
      case k::interleave: {
        const cm left(n.left);
        const cm right(n.right);
        return cm::choice(cm::interleave(derive(left, name), right),
                          cm::interleave(left, derive(right, name)));
      }
      case k::repeat: {
        const cm body(n.left);
        const auto rest_range = one_fewer(n.range);
        cm rest = rest_range == n.range ? model : cm::repeat(body, rest_range);
        return cm::sequence(derive(body, name), std::move(rest));
      }
    }
    return cm::empty();
  }

  std::size_t
  size(const content_model& model) {
    return content_model::node::count(*model.node_);
  }

  bool
  accepts(const content_model& model, std::span<const qname> names) {
    auto rest = model;
    for (const auto& name : names)
      rest = derive(rest, name);
    return nullable(rest);
  }

} // namespace xb::validation
