#pragma once

#include <xb/expat_reader.hpp>
#include <xb/xml_value.hpp>

#include <map>
#include <string>
#include <vector>

namespace xml_test {
  inline std::string
  expanded(const xb::qname& name) {
    return name.namespace_uri().empty()
               ? name.local_name()
               : "{" + name.namespace_uri() + "}" + name.local_name();
  }

  struct event {
    std::string path;
    std::map<std::string, std::string> attributes;
    std::string text;
  };

  // Keep text and child order. Ignore prefix spelling, attribute order and
  // parser chunk boundaries. An absent xsi:nil means false (XSD 1.1 3.3.4.3).
  template <class Observe>
  std::vector<event>
  events(const std::string& xml, Observe observe) {
    xb::expat_reader reader(xml);
    std::vector<event> result;

    struct frame {
      std::string path;
      unsigned children = 0;
    };

    std::vector<frame> stack(1);
    const std::string xsi = "http://www.w3.org/2001/XMLSchema-instance";
    while (reader.read()) {
      auto& parent = stack.back();
      if (reader.node_type() == xb::xml_node_type::start_element) {
        auto path = parent.path + "/" + expanded(reader.name()) + "[" +
                    std::to_string(++parent.children) + "]";
        stack.push_back({path});
        result.push_back({path, {}, {}});
        for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
          const auto& name = reader.attribute_name(i);
          auto value = std::string(reader.attribute_value(i));
          if (name == xb::qname{xsi, "nil"}) {
            if (!xb::parse<bool>(value)) continue;
            value = "true";
          }
          if (name == xb::qname{xsi, "type"})
            value = expanded(xb::parse_qname(value, reader));
          result.back().attributes.emplace(expanded(name), value);
        }
        observe(reader, path, result);
      } else if (reader.node_type() == xb::xml_node_type::characters) {
        if (!observe(reader, parent.path, result)) continue;
        const auto path = parent.path + "/text()";
        if (result.empty() || result.back().path != path)
          result.push_back({path, {}, {}});
        result.back().text += reader.text();
      } else {
        observe(reader, parent.path, result);
        stack.pop_back();
      }
    }
    return result;
  }

  inline std::string
  difference(const std::vector<event>& left, const std::vector<event>& right) {
    for (std::size_t i = 0; i < left.size(); ++i) {
      const auto& a = left[i];
      if (i >= right.size() || a.path != right[i].path ||
          a.text != right[i].text)
        return a.path;
      const auto& b = right[i];
      for (const auto& [name, value] : a.attributes)
        if (!b.attributes.contains(name) || b.attributes.at(name) != value)
          return a.path + "/@" + name;
      for (const auto& [name, value] : b.attributes)
        if (!a.attributes.contains(name)) return a.path + "/@" + name;
    }
    return right.size() > left.size() ? right[left.size()].path : "";
  }

  inline std::string
  difference(const std::string& expected, const std::string& actual) {
    const auto raw = [](const auto&, const auto&, auto&) { return true; };
    return difference(events(expected, raw), events(actual, raw));
  }
} // namespace xml_test
