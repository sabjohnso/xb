#include "subtree.hpp"
#include <algorithm>
#include <set>

namespace xb::validation::detail {
  subtree::subtree(const xml_reader& event) : name(event.name()) {
    for (std::size_t i = 0; i < event.attribute_count(); ++i)
      attributes[event.attribute_name(i)].text = event.attribute_value(i);
  }

  namespace {
    bool
    matches(const qname& test, const qname& name) {
      return test == name || (test.local_name() == "*" &&
                              (test.namespace_uri().empty() ||
                               test.namespace_uri() == name.namespace_uri()));
    }

    using nodes = std::vector<const subtree*>;

    nodes
    select(const subtree& root, const identity_path& path) {
      nodes current{&root};
      if (path.descendants) {
        for (std::size_t i = 0; i < current.size(); ++i) {
          const auto& children = current[i]->children;
          current.insert(current.end(), children.begin(), children.end());
        }
      }
      const auto count = path.steps.size() - (path.attribute ? 1U : 0U);
      for (std::size_t i = 0; i < count; ++i) {
        nodes next;
        for (const auto* parent : current)
          for (const auto* child : parent->children)
            if (matches(path.steps[i], child->name)) next.push_back(child);
        current = std::move(next);
      }
      return current;
    }

    using tuple = std::vector<const typed_text*>;
    using table = std::vector<tuple>;

    std::set<const typed_text*>
    field_values(const subtree& row, const identity_query& query) {
      std::set<const typed_text*> values;
      for (const auto& path : query) {
        for (const auto* node : select(row, path)) {
          if (path.attribute) {
            for (const auto& [name, text] : node->attributes)
              if (matches(path.steps.back(), name)) values.insert(&text);
          } else if (!node->nil)
            values.insert(node);
        }
      }
      return values;
    }

    const value&
    atomic(const value& v) {
      return v.kind == primitive::list && v.items.size() == 1 ? v.items.front()
                                                              : v;
    }

    bool
    contains(const table& rows, const tuple& key) {
      return std::ranges::any_of(rows, [&](const tuple& row) {
        return std::ranges::equal(
            row, key, [](const typed_text* a, const typed_text* b) {
              if (a->parsed && b->parsed)
                return compare(atomic(*a->parsed), atomic(*b->parsed)) ==
                       std::partial_ordering::equivalent;
              return a->text == b->text;
            });
      });
    }
  } // namespace

  std::optional<std::string>
  check_identities(const subtree& root,
                   const std::vector<identity_constraint>& rules) {
    std::map<qname, table> keys;
    // Evaluate references after all keys, independent of declaration order.
    for (bool refs : {false, true}) {
      for (const auto& rule : rules) {
        if ((rule.kind == identity_kind::keyref) != refs) continue;
        std::set<const subtree*> rows;
        for (const auto& path : rule.selector) {
          const auto found = select(root, path);
          rows.insert(found.begin(), found.end());
        }
        auto& entries = keys[refs ? rule.refer : rule.name];
        for (const auto* row : rows) {
          tuple fields;
          for (const auto& query : rule.fields) {
            const auto values = field_values(*row, query);
            if (values.size() > 1)
              return "Multiple values for field of " + rule.name.local_name();
            if (!values.empty()) fields.push_back(*values.begin());
          }
          if (fields.size() != rule.fields.size()) {
            if (rule.kind == identity_kind::key)
              return "Missing key field for " + rule.name.local_name();
          } else if (refs) {
            if (!contains(entries, fields))
              return "Unresolved key reference " + rule.name.local_name();
          } else if (contains(entries, fields)) {
            return "Duplicate value for " + rule.name.local_name();
          } else
            entries.push_back(std::move(fields));
        }
      }
    }
    return std::nullopt;
  }
} // namespace xb::validation::detail
