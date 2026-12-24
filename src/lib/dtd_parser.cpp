#include "dtd_subset.hpp"
#include "feature_log.hpp"
#include <algorithm>
#include <exception>
#include <expat.h>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <xb/dtd_parser.hpp>
#include <xb/expat_reader.hpp>

namespace xb {
  namespace {
    using handle = std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)>;

    dtd::quantifier
    quantifier(XML_Content_Quant q) {
      switch (q) {
        case XML_CQUANT_OPT:
          return dtd::quantifier::optional;
        case XML_CQUANT_REP:
          return dtd::quantifier::zero_or_more;
        case XML_CQUANT_PLUS:
          return dtd::quantifier::one_or_more;
        default:
          return dtd::quantifier::one;
      }
    }

    dtd::content_particle
    particle(const XML_Content& model, unsigned depth) {
      if (depth > 256)
        throw std::runtime_error("dtd_parser: content model nesting limit");
      dtd::content_particle p;
      p.quant = quantifier(model.quant);
      if (model.type == XML_CTYPE_NAME)
        p.name = model.name;
      else {
        p.kind = model.type == XML_CTYPE_SEQ ? dtd::particle_kind::sequence
                                             : dtd::particle_kind::choice;
        for (unsigned i = 0; i < model.numchildren; ++i)
          p.children.push_back(particle(model.children[i], depth + 1));
      }
      return p;
    }

    dtd::content_spec
    content(const XML_Content& model) {
      dtd::content_spec spec;
      switch (model.type) {
        case XML_CTYPE_EMPTY:
          break;
        case XML_CTYPE_ANY:
          spec.kind = dtd::content_kind::any;
          break;
        case XML_CTYPE_MIXED:
          spec.kind = dtd::content_kind::mixed;
          for (unsigned i = 0; i < model.numchildren; ++i)
            spec.mixed_names.emplace_back(model.children[i].name);
          break;
        default:
          spec.kind = dtd::content_kind::children;
          spec.particle = particle(model, 0);
      }
      return spec;
    }

    // XML 1.0 [55]-[60]. Expat supplies an enumeration as "(a|b|...)".
    dtd::attribute_type
    attribute_type(std::string_view type, std::vector<std::string>& values) {
      using enum dtd::attribute_type;
      if (type == "CDATA") return cdata;
      if (type == "ID") return id;
      if (type == "IDREF") return idref;
      if (type == "IDREFS") return idrefs;
      if (type == "ENTITY") return entity;
      if (type == "ENTITIES") return entities;
      if (type == "NMTOKEN") return nmtoken;
      if (type == "NMTOKENS") return nmtokens;
      const auto kind = type.starts_with("NOTATION") ? notation : enumeration;
      type.remove_prefix(type.find('(') + 1);
      type.remove_suffix(1);
      while (!type.empty()) {
        auto bar = type.find('|');
        values.emplace_back(type.substr(0, bar));
        if (bar == type.npos) break;
        type.remove_prefix(bar + 1);
      }
      return kind;
    }

    // XML 1.0 [29], [49]-[51], [62]-[63]. Expat checks the expanded
    // grammar. Delimiters split across replacement boundaries are a VC.
    // IgnoreSectContents [64] can contain arbitrary quotes and nested sections.
    std::size_t
    ignored_end(std::string_view text) {
      std::size_t depth = 1;
      for (std::size_t i = 0; i < text.size(); ++i) {
        if (text.substr(i).starts_with("<![")) {
          ++depth;
          i += 2;
        } else if (text.substr(i).starts_with("]]>")) {
          if (--depth == 0) return i + 3;
          i += 2;
        }
      }
      return text.size();
    }

    template <class Visit>
    void
    markup(std::string_view text, Visit visit) {
      while (!text.empty()) {
        std::string_view end;
        if (text.starts_with("<![")) {
          auto bracket = text.find('[', 3);
          if (bracket != text.npos) {
            auto keyword = text.substr(3, bracket - 3);
            auto start = keyword.find_first_not_of(" \t\r\n");
            if (start != keyword.npos &&
                keyword.substr(start).starts_with("IGNORE")) {
              text.remove_prefix(bracket + 1);
              text.remove_prefix(ignored_end(text));
              continue;
            }
          }
        }
        if (text.starts_with("<!--"))
          end = "-->";
        else if (text.starts_with("<?"))
          end = "?>";
        else if (text.front() == '\'' || text.front() == '"')
          end = text.substr(0, 1);
        if (!end.empty()) {
          auto pos = text.find(end, 1);
          if (pos == text.npos) break;
          text.remove_prefix(pos + end.size());
        } else {
          visit(text);
          text.remove_prefix(1);
        }
      }
    }

    bool
    balanced(std::string_view replacement) {
      int groups = 0, declarations = 0, sections = 0;
      bool nested = true;
      markup(replacement, [&](std::string_view rest) {
        switch (rest.front()) {
          case '(':
            ++groups;
            break;
          case ')':
            nested &= --groups >= 0;
            break;
          case '<':
            ++declarations;
            break;
          case '>':
            nested &= --declarations >= 0;
            break;
          case '[':
            ++sections;
            break;
          case ']':
            nested &= --sections >= 0;
            break;
        }
      });
      return nested && !groups && !declarations && !sections;
    }

    void
    check_boundaries(std::string_view source, const dtd::document& doc) {
      std::unordered_set<std::string_view> split;
      for (auto& e : doc.entities)
        if (e.is_parameter && !balanced(e.value)) split.insert(e.name);
      if (!split.empty())
        markup(source, [&](std::string_view rest) {
          if (rest.front() == '%' && rest.size() > 1 &&
              std::string_view(" \t\r\n").find(rest[1]) != rest.npos) {
            return;
          }
          if (rest.front() == '%') {
            auto name = rest.substr(1, rest.find(';') - 1);
            if (split.contains(name))
              throw dtd_validity_error("Improper parameter entity nesting: " +
                                       std::string(name));
          }
        });
    }

    struct declarations {
      const detail::subset_resolver& resolver;
      XML_Parser parser;
      std::string_view source;
      dtd::document doc;
      std::exception_ptr failure;
      std::size_t previous = 0;

      template <class F>
      static void
      collect(void* data, F f) noexcept {
        auto& state = *static_cast<declarations*>(data);
        try {
          f(state);
        } catch (...) {
          state.failure = std::current_exception();
          XML_StopParser(state.parser, XML_FALSE);
        }
      }

      static void XMLCALL
      element(void* data, const char* name, XML_Content* model) {
        collect(data, [&](declarations& d) {
          d.doc.elements.push_back({name, content(*model)});
        });
        XML_FreeContentModel(static_cast<declarations*>(data)->parser, model);
      }

      static void XMLCALL
      attribute(void* data, const char* owner, const char* name,
                const char* type, const char* value, int required) {
        collect(data, [&](declarations& d) {
          // One callback per attribute. Preserve adjacent lists for the same
          // owner.
          auto& lists = d.doc.attlists;
          auto at = std::min(
              d.source.size(),
              static_cast<std::size_t>(XML_GetCurrentByteIndex(d.parser)));
          if (lists.empty() || lists.back().element_name != owner ||
              d.source.substr(d.previous, at - d.previous).find("<!ATTLIST") !=
                  std::string_view::npos)
            lists.push_back({owner, {}});
          d.previous = at;
          dtd::attribute_def a;
          a.name = name;
          a.type = attribute_type(type, a.enum_values);
          if (value) {
            a.dflt =
                required ? dtd::default_kind::fixed : dtd::default_kind::value;
            a.default_value = value;
          } else if (required)
            a.dflt = dtd::default_kind::required;
          lists.back().attributes.push_back(std::move(a));
        });
      }

      static void XMLCALL
      entity(void* data, const char* name, int parameter, const char* value,
             int len, const char*, const char* system, const char* pub,
             const char* notation) {
        collect(data, [&](declarations& d) {
          dtd::entity_decl e;
          e.name = name;
          e.is_parameter = parameter;
          if (value) e.value.assign(value, len);
          if (system) e.system_id = system;
          if (pub) e.public_id = pub;
          if (notation) e.notation = notation;
          d.doc.entities.push_back(std::move(e));
        });
      }

      static void XMLCALL
      notation(void* data, const char* name, const char*, const char*,
               const char*) {
        collect(data,
                [&](declarations& d) { d.doc.notations.emplace_back(name); });
      }

      static void XMLCALL
      skipped(void* data, const char* name, int) {
        collect(data, [&](declarations&) {
          throw std::runtime_error(
              std::string("dtd_parser: undeclared parameter entity ") + name);
        });
      }

      static int XMLCALL
      resolve(XML_Parser active, const char*, const char* base,
              const char* system, const char*) noexcept {
        auto& d = *static_cast<declarations*>(XML_GetUserData(active));
        try {
          if (d.resolver && system) return d.resolver(active, base, system);
        } catch (...) { d.failure = std::current_exception(); }
        return XML_STATUS_ERROR;
      }

      void
      read(const detail::external_subset& external) {
        XML_SetUserData(parser, this);
        XML_SetElementDeclHandler(parser, element);
        XML_SetAttlistDeclHandler(parser, attribute);
        XML_SetNotationDeclHandler(parser, notation);
        XML_SetEntityDeclHandler(parser, entity);
        XML_SetSkippedEntityHandler(parser, skipped);
        XML_SetExternalEntityRefHandler(parser, resolve);
        if (source.size() > std::numeric_limits<int>::max())
          throw std::length_error("dtd_parser: input too large");
        if (!external.base.empty()) {
          parse_chunk(source.substr(0, external.offset), XML_FALSE);
          if (!XML_SetBase(parser, external.base.c_str()))
            throw std::bad_alloc();
        }
        parse_chunk(source.substr(external.offset), XML_TRUE);
      }

      void
      parse_chunk(std::string_view chunk, int final) {
        if (XML_Parse(parser, chunk.data(), static_cast<int>(chunk.size()),
                      final) == XML_STATUS_ERROR) {
          if (failure) std::rethrow_exception(failure);
          throw std::runtime_error(
              "dtd_parser: line " +
              std::to_string(XML_GetCurrentLineNumber(parser)) + ": " +
              XML_ErrorString(XML_GetErrorCode(parser)));
        }
      }
    };
  } // namespace

  dtd::document
  dtd_parser::parse(const std::string& source) {
    return detail::parse_subset(source, {});
  }

  dtd::document
  detail::parse_subset(const std::string& source,
                       const subset_resolver& resolver,
                       const external_subset& external) {
    feature_log::record_dtd(source);
    handle parent(XML_ParserCreate(nullptr), XML_ParserFree);
    if (!parent) throw std::bad_alloc();
    if (!XML_SetParamEntityParsing(parent.get(),
                                   XML_PARAM_ENTITY_PARSING_ALWAYS))
      throw std::runtime_error("dtd_parser: Expat lacks DTD support");
#ifdef XB_HAS_EXPAT_AMPLIFICATION_API
    const expat_reader_options limits;
    XML_SetBillionLaughsAttackProtectionMaximumAmplification(
        parent.get(),
        static_cast<float>(limits.max_billion_laughs_amplification));
    XML_SetBillionLaughsAttackProtectionActivationThreshold(
        parent.get(), limits.billion_laughs_activation_threshold);
#endif
    // Parse as an external subset ([30]), allowing PE references inside
    // declarations.
    handle subset(
        XML_ExternalEntityParserCreate(parent.get(), nullptr, nullptr),
        XML_ParserFree);
    if (!subset) throw std::bad_alloc();
    std::string_view text(source);
    if (external.base.empty()) {
      // Also accept a standalone XML declaration without a TextDecl encoding.
      auto start = text.find_first_not_of(" \t\r\n");
      auto declaration =
          start == text.npos ? std::string_view{} : text.substr(start);
      auto end = declaration.find("?>");
      if (declaration.starts_with("<?xml ") && end != text.npos &&
          declaration.substr(0, end).find("encoding") == text.npos)
        text.remove_prefix(start + end + 2);
    }
    declarations d{resolver, subset.get(), text, {}, {}};
    d.read(external);
    check_boundaries(text, d.doc);
    return std::move(d.doc);
  }
} // namespace xb
