#pragma once

#include <expat.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <xb/expat_reader.hpp>

namespace xb::detail::expat {
  struct attribute {
    qname name;
    std::string value;
  };

  struct ns_decl {
    std::string prefix;
    std::string uri;
  };

  struct event {
    xml_node_type type;
    qname name;
    std::string text;
    std::vector<attribute> attributes;
    std::vector<ns_decl> ns_decls;
    std::size_t depth;
    std::size_t line;
    std::size_t column;
    // For an end event: true when the start event of the same element
    // declares a namespace prefix.
    bool element_declares = false;
  };

  // Hash and equality that let a map with std::string keys take a
  // std::string_view in find().
  struct string_hash {
    using is_transparent = void;

    std::size_t
    operator()(std::string_view text) const {
      return std::hash<std::string_view>{}(text);
    }
  };

  // The namespace URI of each prefix in scope.  For a prefix, the URIs of
  // its declarations in the open elements are in a stack: the innermost
  // declaration is the last.  The views point into the events, which do
  // not change after the parse.
  class prefix_scope {
  public:
    std::string_view
    find(std::string_view prefix) const {
      const auto it = stacks_.find(prefix);
      return it != stacks_.end() && !it->second.empty() ? it->second.back()
                                                        : std::string_view();
    }

    void
    enter(const std::vector<ns_decl>& decls) {
      for (const auto& decl : decls)
        stacks_[decl.prefix].push_back(decl.uri);
    }

    void
    leave(const std::vector<ns_decl>& decls) {
      for (const auto& decl : decls)
        stacks_.find(decl.prefix)->second.pop_back();
    }

  private:
    std::unordered_map<std::string, std::vector<std::string_view>, string_hash,
                       std::equal_to<>>
        stacks_;
  };

  // The event stream owns its names and values, independently of Expat.
  class event_reader final : public xml_reader {
  public:
    explicit event_reader(std::vector<event> events)
        : events_(std::move(events)) {}

    // A DTD matches lexical names, with a fixed binding for xml only.
    void
    qualify_xml_names();

    event_reader(const event_reader&) = delete;
    event_reader&
    operator=(const event_reader&) = delete;
    event_reader(event_reader&&) noexcept = default;
    event_reader&
    operator=(event_reader&&) noexcept = default;

    bool
    read() override;

    xml_node_type
    node_type() const override;

    const qname&
    name() const override;

    std::size_t
    attribute_count() const override;

    const qname&
    attribute_name(std::size_t index) const override;

    std::string_view
    attribute_value(std::size_t index) const override;

    std::string_view
    attribute_value(const qname& name) const override;

    std::string_view
    text() const override;

    std::size_t
    depth() const override;

    std::string_view
    namespace_uri_for_prefix(std::string_view prefix) const override;

    std::size_t
    line() const override;

    std::size_t
    column() const override;

  private:
    std::vector<event> events_;
    std::size_t cursor_ = 0;
    prefix_scope scope_;
    std::vector<std::size_t> declaring_open_;
    void
    enter_event(std::size_t index);
    void
    leave_event(std::size_t index);
  };

  // Single-use parser. Expat passes the active parser to each handler,
  // including handlers inherited by a child. They share one event budget.
  class parser {
  public:
    // Takes ownership of a fresh Expat handle.
    explicit parser(const expat_reader_options& options,
                    XML_Parser handle = XML_ParserCreateNS(nullptr, '\n'));
    parser(const parser&) = delete;
    parser&
    operator=(const parser&) = delete;
    event_reader
    parse(std::string_view xml);

  protected:
    XML_Parser
    handle() const {
      return handle_.get();
    }

    static parser&
    owner(XML_Parser active) {
      return *static_cast<parser*>(XML_GetUserData(active));
    }

    // Close the current text run before recording another kind of event.
    std::size_t
    finish_text() {
      in_text_ = false;
      return events_.size();
    }

  private:
    std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> handle_;
    std::size_t chunk_;
    parse_budget budget;
    std::vector<event> events_;
    std::vector<ns_decl> pending_ns_decls;
    std::vector<std::size_t> open_starts;
    bool in_text_ = false;

    static void XMLCALL
    on_start_ns_decl(void*, const char*, const char*);

  protected:
    static void XMLCALL
    on_start_element(void*, const char*, const char**);
    static void XMLCALL
    on_end_element(void*, const char*);
    static void XMLCALL
    on_character_data(void*, const char*, int);
    void
    add_start_event(XML_Parser, std::string_view, const char**);
  };
} // namespace xb::detail::expat
