#include <xb/any_element.hpp>
#include <xb/xml_reader.hpp>
#include <xb/xml_writer.hpp>

#include <stdexcept>
#include <string>
#include <variant>

namespace xb {

  any_element::any_element(xml_reader& reader) : name_(reader.name()) {
    for (std::size_t i = 0; i < reader.attribute_count(); ++i) {
      attributes_.emplace_back(reader.attribute_name(i),
                               std::string(reader.attribute_value(i)));
    }

    std::size_t start_depth = reader.depth();
    while (reader.read()) {
      switch (reader.node_type()) {
        case xml_node_type::start_element:
          children_.emplace_back(any_element(reader));
          break;
        case xml_node_type::characters:
          children_.emplace_back(std::string(reader.text()));
          break;
        case xml_node_type::end_element:
          if (reader.depth() == start_depth) { return; }
          break;
      }
    }
    throw std::runtime_error("unexpected end of input while parsing element '" +
                             name_.local_name() + "'");
  }

  void
  any_element::write(xml_writer& writer) const {
    writer.start_element(name_);
    for (const auto& attr : attributes_)
      writer.attribute(attr.name(), attr.value());
    for (const auto& child : children_) {
      if (const auto* text = std::get_if<std::string>(&child))
        writer.characters(*text);
      else
        std::get<any_element>(child).write(writer);
    }
    writer.end_element();
  }
} // namespace xb
