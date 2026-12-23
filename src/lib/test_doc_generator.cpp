#include <xb/test_doc_generator.hpp>

#include <xb/ostream_writer.hpp>
#include <xb/test_vector_generator.hpp>

#include <sstream>
#include <string>

namespace xb {

  namespace {

    class xml_renderer {
      xml_writer* writer_ = nullptr;

      void
      write_field(const test_field_value& field, const qname& element_name) {
        std::visit(
            [&](const auto& content) {
              using T = std::decay_t<decltype(content)>;
              if constexpr (std::is_same_v<T, std::string>) {
                // Simple value: write as child element or attribute
                writer_->start_element(field.field_name);
                writer_->characters(content);
                writer_->end_element();
              } else if constexpr (std::is_same_v<
                                       T, std::vector<test_field_value>>) {
                // Nested complex type
                writer_->start_element(field.field_name);
                for (const auto& child : content)
                  write_field(child, field.field_name);
                writer_->end_element();
              } else if constexpr (std::is_same_v<T, std::vector<std::vector<
                                                         test_field_value>>>) {
                // Repeated elements
                for (const auto& instance : content) {
                  for (const auto& f : instance) {
                    write_field(f, element_name);
                  }
                }
              }
            },
            field.content);
      }

    public:
      xml_renderer() = default;

      std::string
      render(const test_vector& vec, const qname& element_name) {
        std::ostringstream oss;
        {
          ostream_writer writer(oss);
          writer_ = &writer;

          writer_->start_element(element_name);

          for (const auto& field : vec.fields)
            write_field(field, element_name);

          writer_->end_element();
        }
        return oss.str();
      }
    };

  } // namespace

  test_doc_generator::test_doc_generator(const schema_set& schemas)
      : schemas_(schemas) {}

  void
  test_doc_generator::generate(
      const qname& element_name,
      std::function<void(const std::string& xml, const std::string& label)>
          sink,
      const test_vector_options& opts) const {
    test_value_generator val_gen(schemas_);
    test_vector_generator vec_gen(schemas_, val_gen);

    auto vectors = vec_gen.generate(element_name, opts);
    xml_renderer renderer;

    for (const auto& vec : vectors) {
      std::string xml = renderer.render(vec, element_name);
      sink(xml, vec.label);
    }
  }

  std::size_t
  test_doc_generator::count(const qname& element_name,
                            const test_vector_options& opts) const {
    test_value_generator val_gen(schemas_);
    test_vector_generator vec_gen(schemas_, val_gen);
    return vec_gen.generate(element_name, opts).size();
  }

} // namespace xb
