#include "table_stream.hpp"

namespace xb::validation {
  void
  detail::table_stream::field(value& v) {
    auto index = v.data.index();
    (*this)(v.kind, index);
    if (reading_) {
      switch (index) {
        case 0:
          v.data.emplace<std::string>();
          break;
        case 1:
          v.data.emplace<bool>();
          break;
        case 2:
          v.data.emplace<decimal>();
          break;
        case 3:
          v.data.emplace<double>();
          break;
        case 4:
          v.data.emplace<temporal>();
          break;
        case 5:
          v.data.emplace<duration_value>();
          break;
        default:
          throw std::invalid_argument("Unknown grammar value");
      }
    }
    std::visit([this](auto& part) { field(part); }, v.data);
    field(v.items);
  }

  void
  detail::table_stream::transfer(grammar::impl& data) {
    std::string version = "xb-grammar-1-" + std::to_string(sizeof(std::size_t));
    auto signature = version;
    field(signature);
    if (signature != version)
      throw std::invalid_argument("Incompatible grammar table");
    (*this)(data.options.simple_types.pattern_engine,
            data.options.state_size_floor, data.options.state_size_factor,
            data.values, data.types, data.elements, data.particles,
            data.type_ids, data.global_attributes, data.global_elements,
            data.name_ids, data.lax_element);
    if (!input_.empty())
      throw std::invalid_argument("Trailing grammar table data");
  }

  std::string
  grammar::tables() const {
    auto copy = *impl_;
    detail::table_stream stream;
    stream.transfer(copy);
    return stream.take();
  }

  grammar
  grammar::from_trusted_tables(std::string_view data) {
    auto result = std::make_shared<impl>();
    detail::table_stream stream(data);
    stream.transfer(*result);
    return grammar(std::move(result));
  }

  std::string
  grammar::cpp_header() const {
    std::string out = R"(#pragma once
#include <xb/validation/grammar.hpp>

namespace xb_generated {
  inline const xb::validation::grammar& document_grammar() {
    static constexpr unsigned char data[] = {
)";
    unsigned col = 0;
    for (char c : tables()) {
      if (col == 0) out += "      ";
      out += std::to_string(static_cast<unsigned char>(c)) + ",";
      if (++col == 20) {
        out += '\n';
        col = 0;
      }
    }
    return out + R"(
    };
    static const auto g = xb::validation::grammar::from_trusted_tables(
        std::string_view(reinterpret_cast<const char*>(data), sizeof(data)));
    return g;
  }
}
)";
  }
} // namespace xb::validation
