#include "table_stream.hpp"
#include <xb/validation/simple_type_checker.hpp>

#include "lexical_rules.hpp"
#include "pattern_matcher.hpp"
#include "simple_type_value.hpp"
#include "xpath.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <vector>

namespace xb::validation {

  namespace {

    namespace d = detail;

    const std::string xs_namespace = "http://www.w3.org/2001/XMLSchema";

    // -- Representation
    //
    // A compiled type is a tree of immutable nodes.  A node has a core (a
    // lexical rule, a list item or the union members) and the facets of
    // each step of its restriction chain, base type first.  A restriction
    // copies the node of its base and adds one step.

    struct type_node;
    using node_ptr = std::shared_ptr<const type_node>;

    // The facets of one restriction step, with the values already parsed.
    // The patterns are alternatives (XSD 1.1 Part 2, 4.3.4.3): the text must
    // match at least one of them.  A step without a pattern has an empty
    // list.
    struct compiled_step {
      std::vector<d::predicate> assertions;
      timezone_rule timezone = timezone_rule::optional;
      std::vector<d::value> enumeration;
      std::vector<d::pattern_matcher> patterns;
      std::optional<d::value> min_inclusive;
      std::optional<d::value> max_inclusive;
      std::optional<d::value> min_exclusive;
      std::optional<d::value> max_exclusive;
      std::optional<std::size_t> length;
      std::optional<std::size_t> min_length;
      std::optional<std::size_t> max_length;
      std::optional<std::size_t> total_digits;
      std::optional<std::size_t> fraction_digits;
    };

    enum class node_shape { atomic, list, union_type };

    struct type_node {
      node_shape shape = node_shape::atomic;
      whitespace_mode whitespace = whitespace_mode::collapse;
      d::rule lexical = d::rule::any_simple; // atomic
      node_ptr item;                         // list
      std::vector<node_ptr> members;         // union
      std::vector<compiled_step> steps;
    };

    // -- Reading a text with a node
    //
    // parse() is the whole meaning of the checker: the other operations are
    // defined with it.

    d::parse_outcome
    parse(const type_node& node, std::string_view text, bool apply_steps,
          const namespace_resolver* bound = nullptr);

    // The whitespace mode that a node applies to a text.  A union does not
    // change the text: its members do.
    whitespace_mode
    mode_of(const type_node& node) {
      return node.shape == node_shape::union_type ? whitespace_mode::preserve
                                                  : node.whitespace;
    }

    // True when the whitespace rule changes the text.
    bool
    changes_text(std::string_view text, whitespace_mode mode) {
      switch (mode) {
        case whitespace_mode::preserve:
          return false;
        case whitespace_mode::replace:
          return text.find_first_of("\t\n\r") != std::string_view::npos;
        default:
          return text.find_first_of("\t\n\r") != std::string_view::npos ||
                 (!text.empty() &&
                  (text.front() == ' ' || text.back() == ' ')) ||
                 text.find("  ") != std::string_view::npos;
      }
    }

    // A text after the whitespace rule.  The text is copied only when the
    // rule changes it.  The original text must live as long as this object.
    class normal_text {
      std::string changed_;
      std::string_view view_;

    public:
      normal_text(std::string_view text, whitespace_mode mode) : view_(text) {
        if (changes_text(text, mode)) {
          changed_ = apply_whitespace(text, mode);
          view_ = changed_;
        }
      }

      normal_text(const normal_text&) = delete;
      normal_text&
      operator=(const normal_text&) = delete;

      std::string_view
      view() const {
        return view_;
      }
    };

    // -- The facets of one step

    bool
    is_above_or_equal(const d::value& v, const d::value& bound) {
      const auto order = d::compare(v, bound);
      return order == std::partial_ordering::greater ||
             order == std::partial_ordering::equivalent;
    }

    bool
    is_below_or_equal(const d::value& v, const d::value& bound) {
      const auto order = d::compare(v, bound);
      return order == std::partial_ordering::less ||
             order == std::partial_ordering::equivalent;
    }

    bool
    is_above(const d::value& v, const d::value& bound) {
      return d::compare(v, bound) == std::partial_ordering::greater;
    }

    bool
    is_below(const d::value& v, const d::value& bound) {
      return d::compare(v, bound) == std::partial_ordering::less;
    }

    // The length of a value: code points, octets or items.  A type of
    // numbers, dates and times has no length.
    std::optional<std::size_t>
    length_of(const d::value& v) {
      switch (v.kind) {
        case d::primitive::list:
          return v.items.size();
        case d::primitive::hex_binary:
        case d::primitive::base64_binary:
          return std::get<std::string>(v.data).size();
        case d::primitive::string:
        case d::primitive::any_uri:
          return d::code_point_count(std::get<std::string>(v.data));
        default:
          return std::nullopt;
      }
    }

    bool
    in_enumeration(const compiled_step& step, const d::value& v) {
      return std::any_of(step.enumeration.begin(), step.enumeration.end(),
                         [&](const d::value& listed) {
                           return d::compare(v, listed) ==
                                  std::partial_ordering::equivalent;
                         });
    }

    // True when the step has no pattern, or the text matches one of them.
    bool
    pattern_holds(const compiled_step& step, std::string_view text) {
      return step.patterns.empty() ||
             std::any_of(step.patterns.begin(), step.patterns.end(),
                         [&](const d::pattern_matcher& pattern) {
                           return pattern.matches(text);
                         });
    }

    bool
    bounds_hold(const compiled_step& step, const d::value& v) {
      return (!step.min_inclusive ||
              is_above_or_equal(v, *step.min_inclusive)) &&
             (!step.max_inclusive ||
              is_below_or_equal(v, *step.max_inclusive)) &&
             (!step.min_exclusive || is_above(v, *step.min_exclusive)) &&
             (!step.max_exclusive || is_below(v, *step.max_exclusive));
    }

    bool
    length_holds(const compiled_step& step, const d::value& v) {
      const auto length = length_of(v);
      return !length || ((!step.length || *length == *step.length) &&
                         (!step.min_length || *length >= *step.min_length) &&
                         (!step.max_length || *length <= *step.max_length));
    }

    bool
    digits_hold(const compiled_step& step, const d::value& v,
                std::string_view text) {
      if (v.kind == d::primitive::decimal &&
          (step.total_digits || step.fraction_digits)) {
        const auto counts =
            d::count_digits(apply_whitespace(text, whitespace_mode::collapse));
        return (!step.total_digits || counts.total <= *step.total_digits) &&
               (!step.fraction_digits ||
                counts.fraction <= *step.fraction_digits);
      } else {
        return true;
      }
    }

    // The reason that the first failing facet of one step gives.
    std::optional<std::string>
    step_failure(const compiled_step& step, const d::value& v,
                 std::string_view text) {
      if (!step.assertions.empty()) {
        d::subtree context;
        context.text = text;
        context.parsed = v;
        for (const auto& test : step.assertions)
          if (!test(context)) return "Simple type assertion failed.";
      }
      if (const auto* time = std::get_if<d::temporal>(&v.data)) {
        if (step.timezone == timezone_rule::required && !time->zone_minutes)
          return "A timezone is required.";
        if (step.timezone == timezone_rule::prohibited && time->zone_minutes)
          return "A timezone is prohibited.";
      }
      if (!step.enumeration.empty() && !in_enumeration(step, v)) {
        return "The value is not one of the listed values.";
      } else if (!pattern_holds(step, text)) {
        return "The text does not match the pattern.";
      } else if (!bounds_hold(step, v)) {
        return "The value is outside the range of the type.";
      } else if (!length_holds(step, v)) {
        return "The length of the value is not allowed.";
      } else if (!digits_hold(step, v, text)) {
        return "The value has too many digits.";
      } else {
        return std::nullopt;
      }
    }

    std::optional<std::string>
    steps_failure(const std::vector<compiled_step>& steps, const d::value& v,
                  std::string_view text) {
      for (const auto& step : steps) {
        auto failure = step_failure(step, v, text);
        if (failure) { return failure; }
      }
      return std::nullopt;
    }

    // -- The core of each shape

    std::vector<std::string_view>
    split_on_spaces(std::string_view text) {
      std::vector<std::string_view> items;
      std::size_t start = 0;
      while (start < text.size()) {
        const auto end = std::min(text.find(' ', start), text.size());
        items.push_back(text.substr(start, end - start));
        start = end + 1;
      }
      return items;
    }

    bool
    resolve_name(d::value& v, const namespace_resolver* resolve) {
      if (resolve &&
          (v.kind == d::primitive::qname || v.kind == d::primitive::notation)) {
        auto& name = std::get<std::string>(v.data);
        const auto colon = name.find(':');
        const auto prefix =
            std::string_view(name).substr(0, colon == name.npos ? 0 : colon);
        const auto uri =
            prefix == "xml"
                ? std::string_view("http://www.w3.org/XML/1998/namespace")
                : (*resolve)(prefix);
        if (!prefix.empty() && uri.empty()) return false;
        // A local NCName cannot contain '}', so the last delimiter is unique.
        name = "{" + std::string(uri) + "}" +
               name.substr(colon == name.npos ? 0 : colon + 1);
      }
      return true;
    }

    d::parse_outcome
    parse_atomic(const type_node& node, std::string_view text,
                 const namespace_resolver* bound) {
      auto outcome = d::parse_lexical(node.lexical, text);
      if (outcome.parsed && !resolve_name(*outcome.parsed, bound)) {
        return d::rejected("The prefix of the qualified name is not bound.");
      } else {
        return outcome;
      }
    }

    d::parse_outcome
    parse_list(const type_node& node, std::string_view text,
               const namespace_resolver* bound) {
      d::value list;
      list.kind = d::primitive::list;
      const auto texts = split_on_spaces(text);
      for (std::size_t i = 0; i < texts.size(); ++i) {
        auto outcome = parse(*node.item, texts[i], true, bound);
        if (!outcome.parsed) {
          return d::rejected("Item " + std::to_string(i + 1) + ": " +
                             outcome.reason);
        }
        list.items.push_back(std::move(*outcome.parsed));
      }
      return d::accepted(std::move(list));
    }

    d::parse_outcome
    parse_union(const type_node& node, std::string_view text,
                const namespace_resolver* bound) {
      for (const auto& member : node.members) {
        auto outcome = parse(*member, text, true, bound);
        if (outcome.parsed) { return outcome; }
      }
      return d::rejected("The text is not valid for any type of the union.");
    }

    d::parse_outcome
    parse_core(const type_node& node, std::string_view text,
               const namespace_resolver* bound) {
      switch (node.shape) {
        case node_shape::list:
          return parse_list(node, text, bound);
        case node_shape::union_type:
          return parse_union(node, text, bound);
        default:
          return parse_atomic(node, text, bound);
      }
    }

    d::parse_outcome
    parse(const type_node& node, std::string_view text, bool apply_steps,
          const namespace_resolver* bound) {
      const normal_text normal(text, mode_of(node));
      auto outcome = parse_core(node, normal.view(), bound);
      if (outcome.parsed && apply_steps) {
        auto failure =
            steps_failure(node.steps, *outcome.parsed, normal.view());
        if (failure) { return d::rejected(std::move(*failure)); }
      }
      return outcome;
    }

    // -- Compilation of the facets

    // A facet value is read with the lexical rules of the base type only:
    // the steps of the base do not apply to it.
    d::value
    facet_value(const type_node& base, const std::string& text,
                const char* facet, const namespace_resolver* ns = nullptr) {
      auto outcome = parse(base, text, false, ns);
      if (outcome.parsed) {
        return std::move(*outcome.parsed);
      } else {
        throw std::invalid_argument(std::string("The value '") + text +
                                    "' of the facet " + facet +
                                    " is not valid: " + outcome.reason);
      }
    }

    // A bound is only for a type with an order.
    bool
    takes_bounds(const type_node& base) {
      return base.shape == node_shape::atomic &&
             d::has_order(d::primitive_of(base.lexical));
    }

    std::optional<d::value>
    bound_value(const type_node& base, const std::optional<std::string>& text,
                const char* facet) {
      if (text && takes_bounds(base)) {
        return facet_value(base, *text, facet);
      } else {
        return std::nullopt;
      }
    }

    compiled_step
    compile_step(const type_node& base, const facet_set& facets,
                 const simple_type_options& options) {
      compiled_step step;
      if (facets.explicit_timezone) {
        if (base.shape != node_shape::atomic ||
            base.lexical < d::rule::date_time ||
            base.lexical > d::rule::g_month)
          throw std::invalid_argument(
              "explicitTimezone requires a date or time type.");
        step.timezone = *facets.explicit_timezone;
        auto inherited = base.lexical == d::rule::date_time_stamp
                             ? timezone_rule::required
                             : timezone_rule::optional;
        for (const auto& prior : base.steps)
          if (prior.timezone != timezone_rule::optional)
            inherited = prior.timezone;
        if (inherited != timezone_rule::optional && step.timezone != inherited)
          throw std::invalid_argument(
              "Incompatible explicitTimezone restriction.");
      }
      for (const auto& text : facets.enumeration) {
        const auto index = step.enumeration.size();
        if (index < facets.enumeration_namespaces.size()) {
          const namespace_resolver ns =
              std::cref(facets.enumeration_namespaces[index]);
          step.enumeration.push_back(
              facet_value(base, text, "enumeration", &ns));
        } else {
          step.enumeration.push_back(facet_value(base, text, "enumeration"));
        }
      }
      for (const auto& pattern : facets.patterns) {
        step.patterns.emplace_back(pattern, options.pattern_engine);
      }
      step.min_inclusive =
          bound_value(base, facets.min_inclusive, "minInclusive");
      step.max_inclusive =
          bound_value(base, facets.max_inclusive, "maxInclusive");
      step.min_exclusive =
          bound_value(base, facets.min_exclusive, "minExclusive");
      step.max_exclusive =
          bound_value(base, facets.max_exclusive, "maxExclusive");
      step.length = facets.length;
      step.min_length = facets.min_length;
      step.max_length = facets.max_length;
      step.total_digits = facets.total_digits;
      step.fraction_digits = facets.fraction_digits;
      return step;
    }

    // The whitespace rule of a restriction.  The rule of the facet can keep
    // or strengthen the rule of the base type, never weaken it (the order
    // of whitespace_mode is the order of strength).
    whitespace_mode
    restricted_whitespace(whitespace_mode base,
                          const std::optional<whitespace_mode>& facet) {
      return facet ? std::max(base, *facet) : base;
    }

    // The restriction of `base` with the facets of one more step.
    node_ptr
    restrict_node(const type_node& base, const facet_set& facets,
                  const simple_type_options& options,
                  const std::vector<assertion>& assertions) {
      auto restricted = std::make_shared<type_node>(base);
      restricted->steps.push_back(compile_step(base, facets, options));
      for (const auto& a : assertions)
        restricted->steps.back().assertions.push_back(
            d::compile_predicate(a.test));
      restricted->whitespace =
          restricted_whitespace(base.whitespace, facets.whitespace);
      return restricted;
    }

    // -- Compilation of the types

    class compiler {
      const schema_set& schemas_;
      const simple_type_options& options_;
      std::vector<qname> active_; // the named types in the compilation

      node_ptr
      compile_builtin(const d::builtin_type& type) {
        auto node = std::make_shared<type_node>();
        node->whitespace = type.whitespace;
        if (!type.list_item.empty()) {
          node->shape = node_shape::list;
          node->item = compile_builtin(*d::find_builtin_type(type.list_item));
          compiled_step at_least_one;
          at_least_one.min_length = 1;
          node->steps.push_back(std::move(at_least_one));
        } else {
          node->lexical = type.lexical;
          if (!type.min_inclusive.empty() || !type.max_inclusive.empty()) {
            node->steps.push_back(range_step(*node, type));
          }
        }
        return node;
      }

      // The range of an integer type, as one step.
      static compiled_step
      range_step(const type_node& node, const d::builtin_type& type) {
        facet_set range;
        if (!type.min_inclusive.empty()) {
          range.min_inclusive = std::string(type.min_inclusive);
        }
        if (!type.max_inclusive.empty()) {
          range.max_inclusive = std::string(type.max_inclusive);
        }
        return compile_step(node, range, {});
      }

      node_ptr
      compile_restriction(const simple_type& type) {
        if (!type.base_type_name().local_name().empty()) {
          const node_ptr base = compile_named(type.base_type_name());
          return restrict_node(*base, type.facets(), options_,
                               type.assertions());
        } else {
          throw std::invalid_argument("The simple type " +
                                      type.name().local_name() +
                                      " has no base type.");
        }
      }

      node_ptr
      compile_list(const simple_type& type) {
        auto list = std::make_shared<type_node>();
        list->shape = node_shape::list;
        list->item = compile_named(*type.item_type_name());
        return restrict_node(*list, type.facets(), options_, type.assertions());
      }

      node_ptr
      compile_union(const simple_type& type) {
        auto united = std::make_shared<type_node>();
        united->shape = node_shape::union_type;
        for (const auto& member : type.member_type_names()) {
          united->members.push_back(compile_named(member));
        }
        return restrict_node(*united, type.facets(), options_,
                             type.assertions());
      }

      node_ptr
      compile_user_type(const simple_type& type) {
        if (type.variety() == simple_type_variety::list &&
            type.item_type_name()) {
          return compile_list(type);
        } else if (type.variety() == simple_type_variety::union_type &&
                   !type.member_type_names().empty()) {
          return compile_union(type);
        } else {
          return compile_restriction(type);
        }
      }

      node_ptr
      compile_schema_type(const qname& name) {
        const simple_type* type = schemas_.find_simple_type(name);
        if (type == nullptr) {
          throw std::invalid_argument("The simple type " + name.local_name() +
                                      " is not defined.");
        } else if (std::find(active_.begin(), active_.end(), name) !=
                   active_.end()) {
          throw std::invalid_argument("The simple type " + name.local_name() +
                                      " is its own base type.");
        } else {
          active_.push_back(name);
          node_ptr node = compile_user_type(*type);
          active_.pop_back();
          return node;
        }
      }

    public:
      compiler(const schema_set& schemas, const simple_type_options& options)
          : schemas_(schemas), options_(options) {}

      node_ptr
      compile_named(const qname& name) {
        const d::builtin_type* builtin =
            name.namespace_uri() == xs_namespace
                ? d::find_builtin_type(name.local_name())
                : nullptr;
        if (builtin != nullptr) {
          return compile_builtin(*builtin);
        } else {
          return compile_schema_type(name);
        }
      }
    };

  } // namespace

  // -- The checker

  struct simple_type_checker::impl {
    node_ptr root;
  };

  std::optional<detail::value>
  detail::value_access::read(const simple_type_checker& checker,
                             std::string_view text,
                             const namespace_resolver& resolve) {
    return parse(*checker.impl_->root, text, true, &resolve).parsed;
  }

  simple_type_checker::simple_type_checker(std::shared_ptr<const impl> compiled)
      : impl_(std::move(compiled)) {}

  std::optional<std::string>
  simple_type_checker::check(std::string_view text) const {
    return check(text, prefix_check{});
  }

  std::optional<std::string>
  simple_type_checker::check(std::string_view text,
                             const prefix_check& bound) const {
    if (bound) {
      return check_resolved(text, [&bound](std::string_view prefix) {
        return prefix.empty() || bound(prefix) ? prefix : std::string_view{};
      });
    }
    return check_resolved(text, {});
  }

  std::optional<std::string>
  simple_type_checker::check_resolved(std::string_view text,
                                      const namespace_resolver& bound) const {
    auto outcome = parse(*impl_->root, text, true, bound ? &bound : nullptr);
    if (outcome.parsed) {
      return std::nullopt;
    } else {
      return std::move(outcome.reason);
    }
  }

  std::string
  simple_type_checker::normalize(std::string_view text) const {
    return std::string(normal_text(text, mode_of(*impl_->root)).view());
  }

  bool
  simple_type_checker::same_value(std::string_view a,
                                  std::string_view b) const {
    return same_value_resolved(a, {}, b, {});
  }

  bool
  simple_type_checker::same_value_resolved(
      std::string_view a, const namespace_resolver& left, std::string_view b,
      const namespace_resolver& right) const {
    const auto first = parse(*impl_->root, a, true, left ? &left : nullptr);
    const auto second = parse(*impl_->root, b, true, right ? &right : nullptr);
    return first.parsed && second.parsed &&
           d::compare(*first.parsed, *second.parsed) ==
               std::partial_ordering::equivalent;
  }

  xb::validation_engine
  default_pattern_engine() noexcept {
#ifdef XB_HAS_RE2
    return xb::validation_engine::re2;
#else
    return xb::validation_engine::std_regex;
#endif
  }

  bool
  is_builtin_simple_type(const qname& type) {
    return type.namespace_uri() == xs_namespace &&
           d::find_builtin_type(type.local_name()) != nullptr;
  }

  simple_type_checker
  compile_simple_type(const schema_set& schemas, const qname& type,
                      const simple_type_options& options) {
    return simple_type_checker(
        std::make_shared<const simple_type_checker::impl>(
            simple_type_checker::impl{
                compiler(schemas, options).compile_named(type)}));
  }

} // namespace xb::validation

namespace xb::validation::detail {
  void
  table_stream::field(simple_type_checker& checker) {
    auto visit = [&](auto&& self, node_ptr& ptr) -> void {
      auto node = reading_ ? std::make_shared<type_node>()
                           : std::make_shared<type_node>(*ptr);
      (*this)(node->shape, node->whitespace, node->lexical);
      if (node->shape == node_shape::list) self(self, node->item);
      auto members = node->members.size();
      field(members);
      if (reading_) node->members.resize(members);
      for (auto& member : node->members)
        self(self, member);
      auto steps = node->steps.size();
      field(steps);
      if (reading_) node->steps.resize(steps);
      for (auto& s : node->steps) {
        (*this)(s.assertions, s.timezone, s.enumeration, s.patterns,
                s.min_inclusive, s.max_inclusive, s.min_exclusive,
                s.max_exclusive, s.length, s.min_length, s.max_length,
                s.total_digits, s.fraction_digits);
      }
      if (reading_) ptr = std::move(node);
    };
    node_ptr root = reading_ ? nullptr : checker.impl_->root;
    visit(visit, root);
    if (reading_)
      checker.impl_ = std::make_shared<const simple_type_checker::impl>(
          simple_type_checker::impl{std::move(root)});
  }
} // namespace xb::validation::detail
