#pragma once
#include "dtd_rules.hpp"
#include "expat_parser.hpp"
#include "validation/grammar_model.hpp"
#include <optional>
#include <set>
#include <xb/validation/validation_error.hpp>

namespace xb::detail::expat {
  // XML 1.0 §§2.8-2.9 and 3.1 need lexical information lost in xml_reader.
  // Parse after the namespace-aware syntax check. A suite subclass installs
  // its own fixture resolver. The default parser retains the external ban.
  class dtd_instance : public parser {
  public:
    explicit dtd_instance(XML_Parser raw = XML_ParserCreate(nullptr))
        : parser({}, raw) {}

    event_reader
    parse_instance(std::string_view xml, const validation::grammar& grammar) {
      grammar_ = &validation::detail::grammar_access::compiled(grammar);
      xml_ = xml;
      auto active = handle();
      XML_SetXmlDeclHandler(active, xml_decl);
      XML_SetStartDoctypeDeclHandler(active, doctype_decl);
      XML_SetElementDeclHandler(active, declared);
      XML_SetElementHandler(active, start, end);
      XML_SetCharacterDataHandler(active, characters);
      XML_SetStartCdataSectionHandler(active, cdata);
      XML_SetSkippedEntityHandler(active, skipped);
      if (xml.substr(0, xml.find("?>")).find("standalone") !=
          std::string::npos) {
        parser local({}, XML_ParserCreate(nullptr));
        try {
          internal_.emplace(local.parse(xml));
        } catch (const schema_input_error&) { /* Full parse diagnoses external
                                                 references. */
        }
      }
      auto result = parser::parse(xml);
      result.qualify_xml_names();
      if (violation_)
        throw validation::invalid_document(std::move(*violation_));
      return result;
    }

  private:
    using kind = dtd::content_kind;

    struct open_element {
      kind content;
      const dtd::rules* rules;
      XML_Index after_start;
      bool standalone_space;
    };

    std::vector<open_element> open_;
    const validation::grammar::impl* grammar_ = nullptr;
    std::set<std::string> external_children_;
    std::string root_;
    std::optional<validation::validation_error> violation_;

    // Defer reporting until the entire input has passed syntax checks.
    void
    reject(void* data, const char* message) {
      if (!violation_) {
        auto active = static_cast<XML_Parser>(data);
        violation_ = validation::validation_error{
            XML_GetCurrentLineNumber(active),
            XML_GetCurrentColumnNumber(active), "/", message};
      }
    }

    bool standalone_ = false;
    std::optional<event_reader> internal_;
    std::string_view xml_;

    static dtd_instance&
    self(void* data) {
      return static_cast<dtd_instance&>(owner(static_cast<XML_Parser>(data)));
    }

    static void XMLCALL
    xml_decl(void* data, const char*, const char*, int standalone) {
      auto& s = self(data);
      if (data == s.handle()) s.standalone_ = standalone == 1;
    }

    static void XMLCALL
    doctype_decl(void* data, const char* name, const char*, const char*, int) {
      self(data).root_ = name;
    }

    static void XMLCALL
    declared(void* data, const char* name, XML_Content* model) {
      auto& s = self(data);
      if (data != s.handle() &&
          (model->type == XML_CTYPE_SEQ || model->type == XML_CTYPE_CHOICE))
        s.external_children_.insert(name);
      XML_FreeContentModel(static_cast<XML_Parser>(data), model);
    }

    static void XMLCALL
    skipped(void* data, const char*, int) {
      self(data).reject(data, "Undeclared entity");
    }

    // XML 1.0 §2.9 compares the normalized attribute values with those
    // obtained in the absence of external declarations.
    bool
    same_attributes(const char** attrs) {
      while (internal_->read()) {
        if (internal_->node_type() != xml_node_type::start_element) continue;
        std::size_t i = 0;
        for (; attrs[2 * i]; ++i) {
          if (i >= internal_->attribute_count() ||
              internal_->attribute_name(i).local_name() != attrs[2 * i] ||
              internal_->attribute_value(i) != attrs[2 * i + 1])
            return false;
        }
        return i == internal_->attribute_count();
      }
      return false;
    }

    static void XMLCALL
    start(void* data, const char* name, const char** attrs) {
      auto& s = self(data);
      auto active = static_cast<XML_Parser>(data);
      if (s.open_.empty() && !s.root_.empty() && name != s.root_)
        s.reject(data, "Root element differs from DOCTYPE");
      if (s.standalone_ && s.internal_ && !s.same_attributes(attrs))
        s.reject(data,
                 "External attribute declaration affects standalone document");
      auto key = dtd::xml_name(name);
      auto found = s.grammar_->dtd_elements.find(key);
      const auto* rules = found == s.grammar_->dtd_elements.end()
                              ? nullptr
                              : found->second.get();
      auto content = rules && rules->kinds.contains(key) ? rules->kinds.at(key)
                                                         : kind::any;
      s.open_.push_back(
          {content, rules,
           XML_GetCurrentByteIndex(active) + XML_GetCurrentByteCount(active),
           s.standalone_ && s.external_children_.contains(name)});
      on_start_element(data, name, attrs);
    }

    static void XMLCALL
    end(void* data, const char* name) {
      auto& s = self(data);
      auto active = static_cast<XML_Parser>(data);
      // Even markup and zero-length entity replacements count in EMPTY.
      if (s.open_.back().content == kind::empty &&
          XML_GetCurrentByteIndex(active) > s.open_.back().after_start)
        s.reject(data, "Content inside EMPTY element");
      s.open_.pop_back();
      on_end_element(data, name);
    }

    static void XMLCALL
    cdata(void* data) {
      auto& s = self(data);
      if (!s.open_.empty() && s.open_.back().content == kind::children)
        s.reject(data, "CDATA in element-only content");
    }

    static void XMLCALL
    characters(void* data, const char* text, int size) {
      auto& s = self(data);
      if (!s.open_.empty() && s.open_.back().content == kind::children) {
        if (s.open_.back().standalone_space)
          s.reject(
              data,
              "External element declaration affects standalone whitespace");
        if (data == s.handle()) {
          auto at =
              static_cast<std::size_t>(XML_GetCurrentByteIndex(s.handle()));
          auto count = XML_GetCurrentByteCount(s.handle());
          if (at < s.xml_.size() && s.xml_[at] == '&') {
            auto ref = std::string_view(s.xml_).substr(at, count);
            if (ref.starts_with("&#") ||
                s.open_.back().rules->references.contains(std::string(ref)))
              s.reject(data, "Character reference in element-only content");
          }
        }
      }
      on_character_data(data, text, size);
    }
  };
} // namespace xb::detail::expat
