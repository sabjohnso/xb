#include <xb/expat_reader.hpp>
#include <xb/namespace_uri.hpp>
#include <xb/schema_error.hpp>

#include "feature_log.hpp"

#include <expat.h>

#include <algorithm>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace xb {

  namespace {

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
      std::unordered_map<std::string, std::vector<std::string_view>,
                         string_hash, std::equal_to<>>
          stacks_;
    };

    // Expat separates URI and local name with a newline. Only the
    // two components are stored, once per occurrence.
    struct expanded_name {
      std::string_view uri;
      std::string_view local;

      explicit expanded_name(std::string_view name) : local(name) {
        const auto sep = name.find('\n');
        if (sep != name.npos) {
          uri = name.substr(0, sep);
          local = name.substr(sep + 1);
        }
      }

      std::size_t
      size() const {
        return uri.size() + local.size();
      }

      qname
      copy() const {
        return {std::string(uri), std::string(local)};
      }
    };

  } // namespace

  struct expat_reader::impl {
    std::vector<event> events;
    std::size_t cursor = 0;
    std::size_t current_depth = 0;
    std::vector<ns_decl> pending_ns_decls;
    XML_Parser parser = nullptr; // set during parsing for line/column capture
    parse_budget budget;

    explicit impl(const parse_limits& limits) : budget(limits) {}

    void
    stop() {
      XML_StopParser(parser, XML_FALSE);
    }

    // The index of the start event of each open element, innermost last.
    std::vector<std::size_t> open_starts;
    // The prefixes in scope at the event that read() reached, and the start
    // events of the open elements that declare a prefix, innermost last.
    prefix_scope scope;
    std::vector<std::size_t> declaring_open;

    static void XMLCALL
    on_start_ns_decl(void* user_data, const char* prefix, const char* uri) {
      auto* self = static_cast<impl*>(user_data);
      const std::string_view key = prefix ? prefix : "";
      const std::string_view value = uri ? uri : "";
      if (self->budget.retain(key.size()) &&
          self->budget.retain(value.size())) {
        self->pending_ns_decls.push_back(
            {std::string(key), std::string(value)});
      } else {
        self->stop();
      }
    }

    static void XMLCALL
    on_start_element(void* user_data, const char* name, const char** atts) {
      auto* self = static_cast<impl*>(user_data);
      const expanded_name element(name);
      if (self->budget.can_enter(self->current_depth) && self->budget.event() &&
          self->budget.retain(element.size())) {
        self->add_start_event(element, atts);
      } else {
        self->stop();
      }
    }

    void
    add_start_event(const expanded_name& name, const char** atts) {
      current_depth++;

      event ev;
      ev.type = xml_node_type::start_element;
      ev.name = name.copy();
      ev.depth = current_depth;
      ev.line = static_cast<std::size_t>(XML_GetCurrentLineNumber(parser));
      ev.column = static_cast<std::size_t>(XML_GetCurrentColumnNumber(parser));
      ev.ns_decls = std::move(pending_ns_decls);
      pending_ns_decls.clear();

      for (const char** p = atts; *p != nullptr; p += 2) {
        const expanded_name attr(p[0]);
        const std::string_view value(p[1]);
        if (budget.retain(attr.size()) && budget.retain(value.size())) {
          ev.attributes.push_back({attr.copy(), std::string(value)});
        } else {
          stop();
          return;
        }
      }

      open_starts.push_back(events.size());
      events.push_back(std::move(ev));
    }

    static void XMLCALL
    on_end_element(void* user_data, const char* name) {
      auto* self = static_cast<impl*>(user_data);

      const expanded_name element(name);
      if (self->budget.event() && self->budget.retain(element.size())) {
        event ev;
        ev.type = xml_node_type::end_element;
        ev.name = element.copy();
        ev.depth = self->current_depth;
        ev.line =
            static_cast<std::size_t>(XML_GetCurrentLineNumber(self->parser));
        ev.column =
            static_cast<std::size_t>(XML_GetCurrentColumnNumber(self->parser));
        ev.element_declares =
            !self->events[self->open_starts.back()].ns_decls.empty();

        self->events.push_back(std::move(ev));
        self->open_starts.pop_back();
        self->current_depth--;
      } else {
        self->stop();
      }
    }

    static void XMLCALL
    on_character_data(void* user_data, const char* s, int len) {
      auto* self = static_cast<impl*>(user_data);

      const auto bytes = static_cast<std::size_t>(len);
      const bool extending =
          !self->events.empty() &&
          self->events.back().type == xml_node_type::characters;
      if ((extending || self->budget.event()) && self->budget.text(bytes)) {
        if (extending) {
          self->events.back().text.append(s, bytes);
        } else {
          self->add_text_event(s, bytes);
        }
      } else {
        self->stop();
      }
    }

    void
    add_text_event(const char* s, std::size_t bytes) {
      event ev;
      ev.type = xml_node_type::characters;
      ev.text.assign(s, bytes);
      ev.depth = current_depth;
      ev.line = static_cast<std::size_t>(XML_GetCurrentLineNumber(parser));
      ev.column = static_cast<std::size_t>(XML_GetCurrentColumnNumber(parser));
      events.push_back(std::move(ev));
    }

    // The prefix scope holds the declarations of an element from its start
    // event up to and including its end event.
    void
    enter_event(std::size_t index) {
      const auto& ev = events[index];
      if (ev.type == xml_node_type::start_element && !ev.ns_decls.empty()) {
        scope.enter(ev.ns_decls);
        declaring_open.push_back(index);
      }
    }

    void
    leave_event(std::size_t index) {
      const auto& ev = events[index];
      if (ev.type == xml_node_type::end_element && ev.element_declares) {
        scope.leave(events[declaring_open.back()].ns_decls);
        declaring_open.pop_back();
      }
    }
  };

  namespace {

    /// External entity reference handler that refuses every external
    /// entity. Used as the default to mitigate XXE.
    int XMLCALL
    refuse_external_entity(XML_Parser /*parser*/, const XML_Char* /*context*/,
                           const XML_Char* /*base*/,
                           const XML_Char* /*system_id*/,
                           const XML_Char* /*public_id*/) {
      return XML_STATUS_ERROR;
    }

    /// Apply the security-relevant configuration to a freshly created
    /// expat parser instance.
    void
    configure_security(XML_Parser parser, const expat_reader_options& opts) {
      if (!opts.allow_external_entities) {
        XML_SetExternalEntityRefHandler(parser, refuse_external_entity);
        XML_SetParamEntityParsing(parser, XML_PARAM_ENTITY_PARSING_NEVER);
        XML_UseForeignDTD(parser, XML_FALSE);
      }

#ifdef XB_HAS_EXPAT_AMPLIFICATION_API
      XML_SetBillionLaughsAttackProtectionMaximumAmplification(
          parser, static_cast<float>(opts.max_billion_laughs_amplification));
      XML_SetBillionLaughsAttackProtectionActivationThreshold(
          parser, static_cast<unsigned long long>(
                      opts.billion_laughs_activation_threshold));
      XML_SetReparseDeferralEnabled(parser, XML_TRUE);
#endif
    }

    // Gives xml to the parser in chunks of at most chunk bytes.  Only the
    // last call has isFinal set.  An empty document gives one final call.
    XML_Status
    parse_in_chunks(XML_Parser parser, std::string_view xml,
                    std::size_t chunk) {
      XML_Status status = XML_STATUS_OK;
      std::size_t offset = 0;
      bool last = false;
      while (!last && status != XML_STATUS_ERROR) {
        const std::size_t size = std::min(chunk, xml.size() - offset);
        last = offset + size == xml.size();
        status = XML_Parse(parser, xml.data() + offset, static_cast<int>(size),
                           last ? XML_TRUE : XML_FALSE);
        offset += size;
      }
      return status;
    }

    std::string
    parse_error_message(XML_Parser parser) {
      std::string msg = "XML parse error at line ";
      msg += std::to_string(XML_GetCurrentLineNumber(parser));
      msg += ": ";
      msg += XML_ErrorString(XML_GetErrorCode(parser));
      return msg;
    }

    // The largest number of bytes that the reader gives to expat in one call
    // (256 MiB).
    constexpr std::size_t max_parse_chunk_size = std::size_t{1} << 28;

    // The number of bytes that the reader gives to expat in one call:
    // parse_chunk_size, lowered to max_parse_chunk_size when it is larger.
    // Throws std::invalid_argument when parse_chunk_size is 0.
    constexpr std::size_t
    effective_parse_chunk_size(std::size_t requested) {
      if (requested != 0) {
        return std::min(requested, max_parse_chunk_size);
      } else {
        throw std::invalid_argument(
            "expat_reader: parse_chunk_size must not be 0");
      }
    }

    constexpr std::size_t cap = 256u * 1024 * 1024;
    static_assert(effective_parse_chunk_size(cap - 1) == cap - 1);
    static_assert(effective_parse_chunk_size(cap) == cap);
    static_assert(effective_parse_chunk_size(cap + 1) == cap);
    static_assert(effective_parse_chunk_size(
                      std::numeric_limits<std::size_t>::max()) == cap);

  } // namespace

  expat_reader::expat_reader(std::string_view xml)
      : expat_reader(xml, expat_reader_options{}) {}

  expat_reader::expat_reader(std::string_view xml,
                             const expat_reader_options& options)
      : impl_(std::make_unique<impl>(options.limits())) {
    const std::size_t chunk =
        effective_parse_chunk_size(options.parse_chunk_size);
    if (!impl_->budget.input(xml.size())) {
      throw parse_limit_error(impl_->budget.exceeded());
    }
    // '\n' as the namespace separator
    XML_Parser parser = XML_ParserCreateNS(nullptr, '\n');
    if (parser == nullptr) {
      throw std::runtime_error("failed to create expat parser");
    }

    impl_->parser = parser;
    XML_SetUserData(parser, impl_.get());
    XML_SetElementHandler(parser, impl::on_start_element, impl::on_end_element);
    XML_SetCharacterDataHandler(parser, impl::on_character_data);
    XML_SetNamespaceDeclHandler(parser, impl::on_start_ns_decl, nullptr);

    configure_security(parser, options);

    XML_Status status = parse_in_chunks(parser, xml, chunk);

    const auto exceeded = impl_->budget.exceeded();
    std::string message;
    if (status == XML_STATUS_ERROR && exceeded == parse_limit::none) {
      message = parse_error_message(parser);
    }
    XML_ParserFree(parser);
    impl_->parser = nullptr;

    if (exceeded != parse_limit::none) throw parse_limit_error(exceeded);
    if (status == XML_STATUS_ERROR) throw schema_input_error(message);

    if (impl_->events.empty()) {
      throw schema_input_error("XML parse error: no content");
    }

    // The first event is the start of the root element.
    feature_log::record_xml(xml, impl_->events.front().name);
  }

  expat_reader::~expat_reader() = default;
  expat_reader::expat_reader(expat_reader&&) noexcept = default;
  expat_reader&
  expat_reader::operator=(expat_reader&&) noexcept = default;

  bool
  expat_reader::read() {
    if (impl_->cursor < impl_->events.size()) {
      if (impl_->cursor > 0) impl_->leave_event(impl_->cursor - 1);
      impl_->enter_event(impl_->cursor);
      impl_->cursor++;
      return true;
    } else {
      return false;
    }
  }

  xml_node_type
  expat_reader::node_type() const {
    return impl_->events[impl_->cursor - 1].type;
  }

  const qname&
  expat_reader::name() const {
    return impl_->events[impl_->cursor - 1].name;
  }

  std::size_t
  expat_reader::attribute_count() const {
    return impl_->events[impl_->cursor - 1].attributes.size();
  }

  const qname&
  expat_reader::attribute_name(std::size_t index) const {
    return impl_->events[impl_->cursor - 1].attributes[index].name;
  }

  std::string_view
  expat_reader::attribute_value(std::size_t index) const {
    return impl_->events[impl_->cursor - 1].attributes[index].value;
  }

  std::string_view
  expat_reader::attribute_value(const qname& attr_name) const {
    const auto& attrs = impl_->events[impl_->cursor - 1].attributes;
    for (const auto& attr : attrs) {
      if (attr.name == attr_name) { return attr.value; }
    }
    return {};
  }

  std::string_view
  expat_reader::text() const {
    return impl_->events[impl_->cursor - 1].text;
  }

  std::size_t
  expat_reader::depth() const {
    return impl_->events[impl_->cursor - 1].depth;
  }

  std::string_view
  expat_reader::namespace_uri_for_prefix(std::string_view prefix) const {
    // Namespaces in XML §3 binds xml even without a declaration.
    if (prefix == "xml") return namespace_uri::xml;
    // One hash lookup: read() keeps the declarations in scope up to date.
    return impl_->scope.find(prefix);
  }

  std::size_t
  expat_reader::line() const {
    return impl_->events[impl_->cursor - 1].line;
  }

  std::size_t
  expat_reader::column() const {
    return impl_->events[impl_->cursor - 1].column;
  }

} // namespace xb
