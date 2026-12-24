#pragma once
#include <unordered_map>
#include <unordered_set>
#include <xb/dtd_model.hpp>
#include <xb/namespace_uri.hpp>
#include <xb/qname.hpp>

namespace xb::dtd {
  inline qname
  xml_name(const std::string& name) {
    return name.starts_with("xml:") ? qname(namespace_uri::xml, name.substr(4))
                                    : qname("", name);
  }

  // Constraints that cannot be represented by the translated XSD types.
  struct rules {
    std::unordered_set<std::string> unparsed;
    std::unordered_set<std::string> references;
    std::unordered_map<qname, content_kind> kinds;

    bool
    empty(const qname& name) const {
      auto it = kinds.find(name);
      return it != kinds.end() && it->second == content_kind::empty;
    }

    std::unordered_map<qname, std::unordered_map<qname, attribute_type>>
        attributes;

    bool
    accepts(const qname& element, const qname& attribute,
            std::string_view value) const;
  };
} // namespace xb::dtd
