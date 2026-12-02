#include "spectest.hpp"

#include <xb/expat_reader.hpp>

#include <map>
#include <optional>
#include <stdexcept>

namespace xb::relaxng_suite {

  namespace {

    // -- The entities of the internal DTD subset
    // -------------------------------

    using entity_table = std::map<std::string, std::string>;

    void
    append_utf8(std::string& out, unsigned long code_point) {
      if (code_point < 0x80) {
        out += static_cast<char>(code_point);
      } else if (code_point < 0x800) {
        out += static_cast<char>(0xC0 | (code_point >> 6));
        out += static_cast<char>(0x80 | (code_point & 0x3F));
      } else if (code_point < 0x10000) {
        out += static_cast<char>(0xE0 | (code_point >> 12));
        out += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code_point & 0x3F));
      } else {
        out += static_cast<char>(0xF0 | (code_point >> 18));
        out += static_cast<char>(0x80 | ((code_point >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code_point & 0x3F));
      }
    }

    // The value of an entity declaration, with its character references
    // replaced.
    std::string
    decode_character_references(std::string_view value) {
      std::string out;
      std::size_t i = 0;
      while (i < value.size()) {
        const auto semicolon = value.find(';', i);
        if (value.compare(i, 2, "&#") == 0 &&
            semicolon != std::string_view::npos) {
          const bool hex = value[i + 2] == 'x';
          const auto digits = std::string(
              value.substr(i + (hex ? 3 : 2), semicolon - i - (hex ? 3 : 2)));
          append_utf8(out, std::stoul(digits, nullptr, hex ? 16 : 10));
          i = semicolon + 1;
        } else {
          out += value[i++];
        }
      }
      return out;
    }

    std::size_t
    skip_spaces(std::string_view text, std::size_t i) {
      while (i < text.size() && (text[i] == ' ' || text[i] == '\t' ||
                                 text[i] == '\n' || text[i] == '\r'))
        ++i;
      return i;
    }

    // Reads the declarations "<!ENTITY name "value">" of the subset.
    entity_table
    parse_entities(std::string_view subset) {
      entity_table entities;
      for (auto at = subset.find("<!ENTITY"); at != std::string_view::npos;
           at = subset.find("<!ENTITY", at)) {
        const auto name_start = skip_spaces(subset, at + 8);
        const auto name_end = subset.find_first_of(" \t\r\n", name_start);
        const auto quote_at = skip_spaces(subset, name_end);
        if (name_end == std::string_view::npos || quote_at >= subset.size() ||
            (subset[quote_at] != '"' && subset[quote_at] != '\''))
          throw std::runtime_error("spectest: an entity declaration that "
                                   "this driver does not read");
        const auto value_end = subset.find(subset[quote_at], quote_at + 1);
        if (value_end == std::string_view::npos)
          throw std::runtime_error("spectest: an entity value without end");
        entities[std::string(
            subset.substr(name_start, name_end - name_start))] =
            decode_character_references(
                subset.substr(quote_at + 1, value_end - quote_at - 1));
        at = value_end;
      }
      return entities;
    }

    std::string
    replace_entities(std::string_view text, const entity_table& entities) {
      std::string out;
      std::size_t i = 0;
      while (i < text.size()) {
        const auto semicolon = text.find(';', i);
        const auto found = text[i] == '&' && semicolon != std::string_view::npos
                               ? entities.find(std::string(
                                     text.substr(i + 1, semicolon - i - 1)))
                               : entities.end();
        if (found != entities.end()) {
          out += found->second;
          i = semicolon + 1;
        } else {
          out += text[i++];
        }
      }
      return out;
    }

    // The text without its DOCTYPE, and with the entities of the internal
    // subset replaced.  The positions of the result are the positions that
    // the reader gives.
    std::string
    expand_internal_entities(std::string_view xml) {
      const auto doctype = xml.find("<!DOCTYPE");
      if (doctype == std::string_view::npos) return std::string(xml);
      const auto subset_start = xml.find('[', doctype);
      const auto subset_end = xml.find("]>", doctype);
      if (subset_start == std::string_view::npos ||
          subset_end == std::string_view::npos)
        throw std::runtime_error("spectest: a DOCTYPE without internal subset");
      const auto entities =
          parse_entities(xml.substr(subset_start, subset_end - subset_start));
      return std::string(xml.substr(0, doctype)) +
             replace_entities(xml.substr(subset_end + 2), entities);
    }

    // -- Positions in the text
    // ---------------------------------------------------

    class line_table {
    public:
      explicit line_table(std::string_view text) {
        starts_.push_back(0);
        for (std::size_t i = 0; i < text.size(); ++i)
          if (text[i] == '\n') starts_.push_back(i + 1);
      }

      // line counts from 1, column from 0.
      std::size_t
      offset(std::size_t line, std::size_t column) const {
        if (line >= 1 && line <= starts_.size()) {
          return starts_[line - 1] + column;
        } else {
          throw std::runtime_error("spectest: a position outside the text");
        }
      }

    private:
      std::vector<std::size_t> starts_;
    };

    struct start_tag_end {
      std::size_t content_start;
      bool self_closing;
    };

    // The end of the start tag that begins at `tag`, outside quotes.
    start_tag_end
    end_of_start_tag(std::string_view text, std::size_t tag) {
      char quote = 0;
      for (std::size_t i = tag; i < text.size(); ++i) {
        if (quote != 0) {
          if (text[i] == quote) quote = 0;
        } else if (text[i] == '"' || text[i] == '\'') {
          quote = text[i];
        } else if (text[i] == '>') {
          return {i + 1, i > tag && text[i - 1] == '/'};
        }
      }
      throw std::runtime_error("spectest: a start tag without end");
    }

    // -- The test cases
    // ----------------------------------------------------------

    // Content that the driver keeps as text: the element is open, and the
    // reader events inside it are not structure.
    struct capture {
      std::string element;
      std::string resource_path;
      std::size_t content_start = 0;
      bool self_closing = false;
      std::size_t nested = 0;
    };

    bool
    is_captured_element(const std::string& name) {
      return name == "resource" || name == "incorrect" || name == "correct" ||
             name == "valid" || name == "invalid";
    }

    class case_collector {
    public:
      explicit case_collector(const std::string& text)
          : text_(text), lines_(text) {}

      void
      read_all(xml_reader& reader) {
        while (reader.read()) {
          switch (reader.node_type()) {
            case xml_node_type::start_element:
              start(reader);
              break;
            case xml_node_type::end_element:
              end(reader);
              break;
            case xml_node_type::characters:
              if (collecting_section_) section_text_ += reader.text();
              break;
          }
        }
      }

      std::vector<test_case>
      take() {
        return std::move(cases_);
      }

    private:
      void
      start(xml_reader& reader) {
        const std::string name(reader.name().local_name());
        if (capture_) {
          ++capture_->nested;
        } else if (name == "testCase") {
          begin_case();
        } else if (in_case_ && name == "section") {
          collecting_section_ = true;
          section_text_.clear();
        } else if (in_case_ && name == "dir") {
          dirs_.emplace_back(reader.attribute_value(qname("", "name")));
        } else if (in_case_ && is_captured_element(name)) {
          begin_capture(reader, name);
        }
      }

      void
      end(xml_reader& reader) {
        const std::string name(reader.name().local_name());
        if (capture_ && capture_->nested > 0) {
          --capture_->nested;
        } else if (capture_) {
          finish_capture(reader);
        } else if (in_case_ && name == "section") {
          collecting_section_ = false;
          if (cases_.back().section.empty())
            cases_.back().section = section_text_;
        } else if (in_case_ && name == "dir") {
          dirs_.pop_back();
        } else if (name == "testCase") {
          finish_case();
        }
      }

      void
      begin_case() {
        test_case test;
        test.number = cases_.size() + 1;
        cases_.push_back(std::move(test));
        in_case_ = true;
        has_schema_ = false;
        dirs_.clear();
      }

      void
      finish_case() {
        if (has_schema_) {
          in_case_ = false;
        } else {
          throw std::runtime_error("spectest: testCase " +
                                   std::to_string(cases_.back().number) +
                                   " has neither incorrect nor correct");
        }
      }

      void
      begin_capture(xml_reader& reader, const std::string& name) {
        capture cap;
        cap.element = name;
        if (name == "resource") {
          for (const auto& dir : dirs_)
            cap.resource_path += dir + "/";
          cap.resource_path +=
              std::string(reader.attribute_value(qname("", "name")));
        }
        const auto tag = lines_.offset(reader.line(), reader.column());
        const auto end = end_of_start_tag(text_, tag);
        cap.content_start = end.content_start;
        cap.self_closing = end.self_closing;
        capture_ = std::move(cap);
      }

      void
      finish_capture(xml_reader& reader) {
        const auto content_end = lines_.offset(reader.line(), reader.column());
        const auto content =
            capture_->self_closing
                ? std::string()
                : text_.substr(capture_->content_start,
                               content_end - capture_->content_start);
        auto& test = cases_.back();
        const auto& element = capture_->element;
        if (element == "resource") {
          test.resources.push_back({capture_->resource_path, content});
        } else if (element == "valid") {
          test.valid.push_back(content);
        } else if (element == "invalid") {
          test.invalid.push_back(content);
        } else {
          test.schema_is_correct = element == "correct";
          test.schema = content;
          has_schema_ = true;
        }
        capture_.reset();
      }

      const std::string& text_;
      line_table lines_;
      std::vector<test_case> cases_;
      std::optional<capture> capture_;
      std::vector<std::string> dirs_;
      std::string section_text_;
      bool in_case_ = false;
      bool has_schema_ = false;
      bool collecting_section_ = false;
    };

    std::string
    case_id(const test_case& test, const std::string& role) {
      const auto section =
          test.section.empty() ? std::string("no-section") : test.section;
      return section + "#case-" + std::to_string(test.number) + "/" + role;
    }

  } // namespace

  std::vector<test_case>
  parse_spectest(std::string_view xml) {
    const auto text = expand_internal_entities(xml);
    try {
      expat_reader reader(text);
      case_collector collector(text);
      collector.read_all(reader);
      return collector.take();
    } catch (const std::runtime_error&) {
      throw;
    } catch (const std::exception& e) {
      throw std::runtime_error(std::string("spectest: ") + e.what());
    }
  }

  std::string
  schema_id(const test_case& test) {
    return case_id(test, "schema");
  }

  std::string
  valid_id(const test_case& test, std::size_t index) {
    return case_id(test, "valid-" + std::to_string(index));
  }

  std::string
  invalid_id(const test_case& test, std::size_t index) {
    return case_id(test, "invalid-" + std::to_string(index));
  }

} // namespace xb::relaxng_suite
