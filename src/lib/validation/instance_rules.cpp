#include "instance_rules.hpp"
#include "../xml_names.hpp"
#include "common_names.hpp"

#include <algorithm>

namespace xb::validation::detail {

  namespace {

    resolved_name
    problem(std::string text) {
      return resolved_name{std::nullopt, std::move(text)};
    }

    resolved_name
    resolve_unprefixed(const xml_reader& event, std::string_view local) {
      const auto uri = event.namespace_uri_for_prefix("");
      return resolved_name{qname(std::string(uri), std::string(local)), {}};
    }

    resolved_name
    resolve_prefixed(const xml_reader& event, std::string_view prefix,
                     std::string_view local) {
      const auto uri = event.namespace_uri_for_prefix(prefix);
      if (!uri.empty()) {
        return resolved_name{qname(std::string(uri), std::string(local)), {}};
      } else {
        return problem("The prefix " + std::string(prefix) +
                       " is not bound to a namespace.");
      }
    }

    bool
    holds(const type_alternative_rule& alternative, const xml_reader& event) {
      if (alternative.condition)
        return alternative.condition->holds(
            find_attribute(event, alternative.condition->attribute()));
      return alternative.expression(subtree(event));
    }

  } // namespace

  std::optional<std::string_view>
  find_attribute(const xml_reader& event, const qname& name) {
    for (std::size_t i = 0; i < event.attribute_count(); ++i) {
      if (event.attribute_name(i) == name) return event.attribute_value(i);
    }
    return std::nullopt;
  }

  std::size_t
  selected_type(const element_rule& element, const xml_reader& event) {
    const auto chosen =
        std::find_if(element.alternatives.begin(), element.alternatives.end(),
                     [&](const type_alternative_rule& alternative) {
                       return holds(alternative, event);
                     });
    return chosen != element.alternatives.end() ? chosen->type : element.type;
  }

  resolved_name
  resolve_type_name(const xml_reader& event, std::string_view text) {
    const auto name = trimmed(text);
    const auto parts = split_qname(name);
    if (parts && !parts->prefix) {
      return resolve_unprefixed(event, parts->local);
    } else if (parts) {
      return resolve_prefixed(event, *parts->prefix, parts->local);
    } else {
      return problem("The value '" + std::string(text) + "' is not a QName.");
    }
  }

} // namespace xb::validation::detail
