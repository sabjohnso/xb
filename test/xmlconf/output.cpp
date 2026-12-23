#include "entity_reader.hpp"
#include "xb_processor.hpp"
#include <map>
#include <vector>

namespace xb::xmlconf_suite {
  namespace {
    // xmlts20130923 sun/cxml.html, CanonXML Datachar.
    void
    escape(std::string& out, std::string_view text) {
      for (char c : text) {
        switch (c) {
          case '&':
            out += "&amp;";
            break;
          case '<':
            out += "&lt;";
            break;
          case '>':
            out += "&gt;";
            break;
          case '"':
            out += "&quot;";
            break;
          case '\t':
            out += "&#9;";
            break;
          case '\n':
            out += "&#10;";
            break;
          case '\r':
            out += "&#13;";
            break;
          default:
            out += c;
        }
      }
    }

    std::string
    declarations(const output_info& info, const std::string& root) {
      if (info.notations.empty() && info.entities.empty()) return {};
      std::string dtd = "<!DOCTYPE " + root + " [\n";
      for (const auto& [name, id] : info.notations)
        dtd += "<!NOTATION " + name + " " + id + ">\n";
      for (const auto& [name, id] : info.entities)
        dtd += "<!ENTITY " + name + " " + id + ">\n";
      return dtd + "]>\n";
    }

    std::string
    render(xml_reader& reader, const output_info& info) {
      std::string root;
      std::vector<bool> element_only;
      std::size_t position = 0;
      auto pi = info.instructions.begin();
      std::string out;
      for (;;) {
        if (pi != info.instructions.end() && pi->first == position)
          out += (pi++)->second;
        if (!reader.read()) break;
        ++position;
        if (reader.node_type() == xml_node_type::characters) {
          if (element_only.empty() || !element_only.back() ||
              reader.text().find_first_not_of(" \r\n\t") !=
                  std::string_view::npos)
            escape(out, reader.text());
        } else if (reader.node_type() == xml_node_type::end_element) {
          element_only.pop_back();
          out += "</" + reader.name().local_name() + ">";
        } else {
          if (root.empty()) {
            root = reader.name().local_name();
            out += declarations(info, root);
          }
          element_only.push_back(
              info.element_only.contains(reader.name().local_name()));
          out += "<" + reader.name().local_name();
          std::map<std::string, std::string_view> attrs;
          for (std::size_t i = 0; i < reader.attribute_count(); ++i)
            attrs.emplace(reader.attribute_name(i).local_name(),
                          reader.attribute_value(i));
          for (const auto& [name, value] : attrs) {
            out += " " + name + "=\"";
            escape(out, value);
            out += '"';
          }
          out += '>';
        }
      }
      return out;
    }
  } // namespace

  check_outcome
  xb_processor::compare_output(const input& doc, const std::string& expected,
                               bool third) const {
    try {
      output_info info;
      info.third = third;
      auto reader = read_input(doc, &info);
      const auto actual = render(reader, info);
      if (actual == expected) return {verdict::valid, {}};
      return {verdict::invalid, third ? "OUTPUT3 differs" : "OUTPUT differs"};
    } catch (const std::exception& e) {
      return {verdict::not_checked,
              std::string("output unchecked: ") + e.what()};
    }
  }
} // namespace xb::xmlconf_suite
