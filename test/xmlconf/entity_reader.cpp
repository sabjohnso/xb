#include "entity_reader.hpp"
#include "doctype.hpp"
#include "dtd_instance.hpp"
#include "dtd_subset.hpp"
#include <algorithm>
#include <exception>
#include <memory>
#include <vector>

namespace xb::xmlconf_suite {
  namespace {
    bool
    amplification(XML_Error error) {
#if XML_MAJOR_VERSION > 2 || (XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION >= 4)
      return error == XML_ERROR_AMPLIFICATION_LIMIT_BREACH;
#else
      (void)error;
      return false;
#endif
    }

    class session final : private detail::expat::dtd_instance {
    public:
      session(const input& doc, output_info* info, bool lexical = false)
          : dtd_instance(info || lexical ? XML_ParserCreate(nullptr)
                                         : XML_ParserCreateNS(nullptr, '\n')),
            resources_(doc.resources), stack_{doc.file}, info_(info) {
        const auto active = handle();
        if (info_) {
          XML_SetProcessingInstructionHandler(active, instruction);
          XML_SetNotationDeclHandler(active, notation);
          if (info_->third) {
            XML_SetUnparsedEntityDeclHandler(active, unparsed);
            XML_SetElementDeclHandler(active, element);
          }
        }
        XML_SetExternalEntityRefHandler(active, resolve);
        if (!XML_SetParamEntityParsing(active, XML_PARAM_ENTITY_PARSING_ALWAYS))
          throw unavailable("Expat lacks parameter entity support");
      }

      detail::expat::event_reader
      read(const std::string& text) {
        try {
          return parser::parse(text);
        } catch (const schema_input_error&) {
          if (amplification(XML_GetErrorCode(handle())))
            throw unavailable("entity amplification limit");
          if (!failure_.empty()) throw unavailable(failure_);
          throw;
        }
      }

      dtd::document
      subset(const input& doc, const std::string& text) {
        detail::external_subset external;
        if (auto d = find_doctype(doc.text); d && d->system_id) {
          external.base = (doc.file.parent_path() / *d->system_id)
                              .lexically_normal()
                              .string();
          if (text.starts_with(d->internal_subset + "\n"))
            external.offset = d->internal_subset.size() + 1;
        }
        return detail::parse_subset(
            text,
            [this](XML_Parser active, const char* base, const char* system) {
              return expand(active, nullptr, base, system);
            },
            external);
      }

      using dtd_instance::parse_instance;

    private:
      static session&
      self(void* data) {
        return static_cast<session&>(owner(static_cast<XML_Parser>(data)));
      }

      static void XMLCALL
      instruction(void* data, const char* target, const char* text) {
        auto& current = self(data);
        current.info_->instructions[current.finish_text()] +=
            "<?" + std::string(target) + " " + text + "?>";
      }

      static std::string
      identifier(const char* system, const char* pub) {
        std::string id = pub ? "PUBLIC '" + std::string(pub) + "'" : "SYSTEM";
        if (system) id += " '" + std::string(system) + "'";
        return id;
      }

      static void XMLCALL
      notation(void* data, const char* name, const char*, const char* system,
               const char* pub) {
        self(data).info_->notations.emplace(name, identifier(system, pub));
      }

      static void XMLCALL
      unparsed(void* data, const char* name, const char*, const char* system,
               const char* pub, const char* format) {
        self(data).info_->entities.emplace(name, identifier(system, pub) +
                                                     " NDATA " + format);
      }

      static void XMLCALL
      element(void* data, const char* name, XML_Content* model) {
        auto& current = self(data);
        if (model->type == XML_CTYPE_SEQ || model->type == XML_CTYPE_CHOICE)
          current.info_->element_only.emplace(name);
        XML_FreeContentModel(static_cast<XML_Parser>(data), model);
      }

      static int XMLCALL
      resolve(XML_Parser arg, const char* context, const char* base,
              const char* system, const char*) noexcept {
        auto& current = self(arg);
        try {
          return current.expand(arg, context, base, system);
        } catch (const std::exception& e) {
          current.failure_ = e.what();
          return XML_STATUS_ERROR;
        }
      }

      int
      expand(XML_Parser parent, const char* context, const char* base,
             const char* system) {
        if (!system || stack_.size() > 16 || ++count_ > 256)
          throw unavailable("external expansion limit");
        const auto resource =
            resources_.load(base ? std::filesystem::path(base) : stack_.front(),
                            system, remaining_);
        if (std::ranges::find(stack_, resource.path) != stack_.end())
          throw unavailable("external entity cycle");
        remaining_ -= resource.text.size();
        std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> child(
            XML_ExternalEntityParserCreate(parent, context, nullptr),
            XML_ParserFree);
        if (!child || !XML_SetBase(child.get(), resource.path.string().c_str()))
          throw unavailable("external parser unavailable");
        stack_.push_back(resource.path);
        const auto status =
            XML_Parse(child.get(), resource.text.data(),
                      static_cast<int>(resource.text.size()), XML_TRUE);
        stack_.pop_back();
        if (status == XML_STATUS_ERROR &&
            amplification(XML_GetErrorCode(child.get())))
          throw unavailable("external expansion limit");
        return status;
      }

      const fixtures& resources_;
      std::vector<std::filesystem::path> stack_;
      output_info* info_;
      std::size_t remaining_ = 1 << 20;
      unsigned count_ = 0;
      std::string failure_;
    };
  } // namespace

  dtd::document
  read_subset(const input& doc, const std::string& text) {
    return session(doc, nullptr).subset(doc, text);
  }

  detail::expat::event_reader
  read_instance(const input& doc, const validation::grammar& grammar) {
    // Namespace errors are syntax failures and cannot establish invalidity.
    read_input(doc);
    return session(doc, nullptr, true).parse_instance(doc.text, grammar);
  }

  detail::expat::event_reader
  read_input(const input& doc, output_info* info) {
    return session(doc, info).read(doc.text);
  }
} // namespace xb::xmlconf_suite
