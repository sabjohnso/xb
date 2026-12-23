#include "validation/common_names.hpp"
#include <stdexcept>
#include <xb/xml_io.hpp>

namespace xb {

  std::string
  read_text(xml_reader& reader) {
    return read_text_or_default(reader, {});
  }

  std::optional<std::string>
  element_text(xml_reader& reader) {
    bool empty = true;
    std::string result;
    auto start_depth = reader.depth();

    while (reader.read()) {
      if (reader.node_type() == xml_node_type::end_element &&
          reader.depth() == start_depth)
        break;
      if (reader.node_type() == xml_node_type::start_element ||
          reader.node_type() == xml_node_type::characters)
        empty = false;
      if (reader.node_type() == xml_node_type::characters)
        result += std::string(reader.text());
    }

    if (empty) return std::nullopt;
    return result;
  }

  std::string
  read_text_or_default(xml_reader& reader, std::string_view fallback) {
    if (auto text = element_text(reader))
      return std::move(*text);
    else
      return std::string(fallback);
  }

  qname
  read_qname_or_default(xml_reader& reader, const qname& fallback) {
    if (auto text = element_text(reader))
      return parse_qname(*text, reader);
    else
      return fallback;
  }

  void
  skip_element(xml_reader& reader) {
    auto start_depth = reader.depth();

    while (reader.read()) {
      if (reader.node_type() == xml_node_type::end_element &&
          reader.depth() == start_depth)
        return;
    }
  }

  namespace {
    const qname nil_name{validation::detail::xsi_namespace, "nil"};
  }

  std::optional<nil_value>
  read_nil(xml_reader& reader) {
    auto flag = find_attribute(reader, nil_name);
    if (flag && parse<bool>(validation::detail::trimmed(*flag))) {
      nil_value nil;
      for (std::size_t i = 0; i < reader.attribute_count(); ++i)
        if (reader.attribute_name(i) != nil_name)
          nil.attributes.emplace_back(reader.attribute_name(i),
                                      std::string(reader.attribute_value(i)));
      skip_element(reader);
      return nil;
    }
    return std::nullopt;
  }

  void
  write_nil(xml_writer& writer, const qname& name, const nil_value& nil) {
    writer.start_element(name);
    writer.attribute(nil_name, "true");
    for (const auto& attr : nil.attributes)
      writer.attribute(attr.name(), attr.value());
    writer.end_element();
  }

  any_element
  read_any_element(xml_reader& reader, const qname& expected) {
    if (reader.name() == expected)
      return any_element(reader);
    else
      throw std::invalid_argument("expected element " + expected.local_name());
  }

  void
  write_any_element(xml_writer& writer, const qname& expected,
                    const any_element& value) {
    if (value.name() == expected)
      value.write(writer);
    else
      throw std::invalid_argument("expected element " + expected.local_name());
  }

} // namespace xb
