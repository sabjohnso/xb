#include "expat_parser.hpp"
#include "feature_log.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace xb::detail::expat {
  namespace {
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

  parser::parser(const expat_reader_options& options, XML_Parser raw)
      : handle_(raw, XML_ParserFree),
        chunk_(effective_parse_chunk_size(options.parse_chunk_size)),
        budget(options.limits()) {
    if (raw) {
      XML_SetUserData(raw, this);
      XML_UseParserAsHandlerArg(raw);
      XML_SetElementHandler(raw, on_start_element, on_end_element);
      XML_SetCharacterDataHandler(raw, on_character_data);
      XML_SetNamespaceDeclHandler(raw, on_start_ns_decl, nullptr);
      configure_security(raw, options);
    } else {
      throw std::runtime_error("failed to create expat parser");
    }
  }

  event_reader
  parser::parse(std::string_view xml) {
    if (budget.input(xml.size())) {
      const auto status = parse_in_chunks(handle(), xml, chunk_);
      if (budget.exceeded() != parse_limit::none)
        throw parse_limit_error(budget.exceeded());
      if (status == XML_STATUS_ERROR)
        throw schema_input_error(parse_error_message(handle()));
      if (events_.empty())
        throw schema_input_error("XML parse error: no content");
      feature_log::record_xml(xml, events_.front().name);
      return event_reader(std::move(events_));
    } else {
      throw parse_limit_error(budget.exceeded());
    }
  }

  void XMLCALL
  parser::on_start_ns_decl(void* arg, const char* prefix, const char* uri) {
    auto active = static_cast<XML_Parser>(arg);
    auto& self = owner(active);
    const std::string_view key = prefix ? prefix : "";
    const std::string_view value = uri ? uri : "";
    if (self.budget.retain(key.size()) && self.budget.retain(value.size())) {
      self.pending_ns_decls.push_back({std::string(key), std::string(value)});
    } else {
      XML_StopParser(active, XML_FALSE);
    }
  }

  void XMLCALL
  parser::on_start_element(void* arg, const char* name, const char** atts) {
    auto active = static_cast<XML_Parser>(arg);
    owner(active).add_start_event(active, name, atts);
  }

  void
  parser::add_start_event(XML_Parser active, std::string_view raw,
                          const char** atts) {
    const expanded_name name(raw);
    if (budget.can_enter(open_starts.size()) && budget.event() &&
        budget.retain(name.size())) {
      event ev;
      ev.type = xml_node_type::start_element;
      ev.name = name.copy();
      ev.depth = open_starts.size() + 1;
      ev.line = static_cast<std::size_t>(XML_GetCurrentLineNumber(active));
      ev.column = static_cast<std::size_t>(XML_GetCurrentColumnNumber(active));
      ev.ns_decls = std::move(pending_ns_decls);
      pending_ns_decls.clear();

      for (const char** p = atts; *p != nullptr; p += 2) {
        const expanded_name attr(p[0]);
        const std::string_view value(p[1]);
        if (budget.retain(attr.size()) && budget.retain(value.size())) {
          ev.attributes.push_back({attr.copy(), std::string(value)});
        } else {
          XML_StopParser(active, XML_FALSE);
          return;
        }
      }

      open_starts.push_back(finish_text());
      events_.push_back(std::move(ev));
    } else {
      XML_StopParser(active, XML_FALSE);
    }
  }

  void XMLCALL
  parser::on_end_element(void* arg, const char* name) {
    auto active = static_cast<XML_Parser>(arg);
    auto& self = owner(active);
    const expanded_name element(name);
    if (self.budget.event() && self.budget.retain(element.size())) {
      self.finish_text();
      event ev;
      ev.type = xml_node_type::end_element;
      ev.name = element.copy();
      ev.depth = self.open_starts.size();
      ev.line = static_cast<std::size_t>(XML_GetCurrentLineNumber(active));
      ev.column = static_cast<std::size_t>(XML_GetCurrentColumnNumber(active));
      ev.element_declares =
          !self.events_[self.open_starts.back()].ns_decls.empty();
      self.events_.push_back(std::move(ev));
      self.open_starts.pop_back();
    } else {
      XML_StopParser(active, XML_FALSE);
    }
  }

  void XMLCALL
  parser::on_character_data(void* arg, const char* s, int len) {
    auto active = static_cast<XML_Parser>(arg);
    auto& self = owner(active);
    const auto bytes = static_cast<std::size_t>(len);
    if ((self.in_text_ || self.budget.event()) && self.budget.text(bytes)) {
      if (!self.in_text_) {
        event ev;
        ev.type = xml_node_type::characters;
        ev.depth = self.open_starts.size();
        ev.line = static_cast<std::size_t>(XML_GetCurrentLineNumber(active));
        ev.column =
            static_cast<std::size_t>(XML_GetCurrentColumnNumber(active));
        self.events_.push_back(std::move(ev));
        self.in_text_ = true;
      }
      self.events_.back().text.append(s, bytes);
    } else {
      XML_StopParser(active, XML_FALSE);
    }
  }

} // namespace xb::detail::expat
