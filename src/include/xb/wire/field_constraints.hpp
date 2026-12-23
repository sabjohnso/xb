#pragma once

#include <xb/namespace_uri.hpp>
#include <xb/restriction_chain.hpp>
#include <xb/wire/binary_codegen.hpp>

#include <charconv>
#include <cstdint>
#include <limits>
#include <set>

namespace xb::wire {
  namespace detail {
    inline void
    collect_types(const schema_set& schemas, const model_group& group,
                  std::map<std::string, qname>& types,
                  std::set<const model_group*>& seen) {
      if (!seen.insert(&group).second) return;
      for (const auto& p : group.particles()) {
        auto* element = std::get_if<element_decl>(&p.term);
        if (const auto* ref = std::get_if<element_ref>(&p.term))
          element = schemas.find_element(ref->ref);
        if (element) {
          const auto& field = element->name().local_name();
          auto [it, inserted] = types.emplace(field, element->type_name());
          if (!inserted && it->second != element->type_name())
            throw std::invalid_argument("Ambiguous XSD field " + field);
        } else if (const auto* nested =
                       std::get_if<std::unique_ptr<model_group>>(&p.term);
                   nested && *nested)
          collect_types(schemas, **nested, types, seen);
        else if (const auto* ref = std::get_if<group_ref>(&p.term)) {
          if (const auto* def = schemas.find_model_group_def(ref->ref))
            collect_types(schemas, def->group(), types, seen);
        }
      }
    }

    inline std::map<std::string, qname>
    field_types(const schema_set& schemas, qname target) {
      std::map<std::string, qname> types;
      std::set<const model_group*> groups;
      std::set<const complex_type*> visited;
      while (const auto* ct = schemas.find_complex_type(target)) {
        if (!visited.insert(ct).second)
          throw std::invalid_argument("Cyclic complex type " +
                                      target.local_name());
        const auto* cc = std::get_if<complex_content>(&ct->content().detail);
        if (!cc) break;
        if (cc->content_model)
          collect_types(schemas, *cc->content_model, types, groups);
        if (cc->derivation != derivation_method::extension) break;
        target = cc->base_type_name;
      }
      return types;
    }

    // Canonical decimal literals avoid injecting schema text into C++ and
    // avoid treating a leading zero as an octal literal.
    template <class Integer>
    std::string
    bound_literal(std::string_view text, const std::string& diagnostic) {
      const auto first = text.find_first_not_of(" \n\r\t");
      if (first == text.npos) throw std::invalid_argument(diagnostic);
      text = text.substr(first, text.find_last_not_of(" \n\r\t") - first + 1);
      if (text.starts_with('+')) text.remove_prefix(1);
      Integer n{};
      auto [end, ec] =
          std::from_chars(text.data(), text.data() + text.size(), n);
      if (ec != std::errc{} || end != text.data() + text.size())
        throw std::invalid_argument(diagnostic);
      if constexpr (std::is_signed_v<Integer>) {
        if (n == std::numeric_limits<Integer>::min())
          return "(-9223372036854775807LL - 1)";
        return std::to_string(n) + "LL";
      }
      return std::to_string(n) + "ULL";
    }

    template <class Message>
    bool
    ascii_field(const Message& message, const std::string& name) {
      for (const auto& item : message.choice) {
        if (std::visit(
                [&](const auto& v) {
                  if constexpr (requires {
                                  v.name;
                                  to_string(*v.encoding);
                                })
                    return v.name == name && v.encoding &&
                           to_string(*v.encoding) == "ascii";
                  return false;
                },
                item))
          return true;
      }
      return false;
    }

    // Fixed three-digit escapes also handle quotes, backslashes and newlines.
    inline std::string
    text_literal(const std::string& text) {
      std::string result = "\"";
      for (unsigned char c : text) {
        result += '\\';
        result += static_cast<char>('0' + (c >> 6));
        result += static_cast<char>('0' + ((c >> 3) & 7));
        result += static_cast<char>('0' + (c & 7));
      }
      return result + "\"";
    }

    struct representation {
      bool integer;
      bool unsign;
      bool ascii;
      bool binary;
      std::string error;

      std::string
      number(std::string_view text, const char* facet) const {
        if (!integer) throw std::invalid_argument(error + facet);
        return unsign ? bound_literal<std::uint64_t>(text, error + facet)
                      : bound_literal<std::int64_t>(text, error + facet);
      }

      void
      append(const simple_type& step, std::vector<std::string>& checks) const {
        const auto& f = step.facets();
        if (!step.assertions().empty())
          throw std::invalid_argument(error + "assertion");
        if (!f.patterns.empty()) throw std::invalid_argument(error + "pattern");
        if (f.explicit_timezone)
          throw std::invalid_argument(error + "explicitTimezone");
        if (f.whitespace && !integer &&
            *f.whitespace != whitespace_mode::preserve)
          throw std::invalid_argument(error + "whiteSpace");
        if (f.fraction_digits && (!integer || *f.fraction_digits != 0))
          throw std::invalid_argument(error + "fractionDigits");
        if (f.total_digits) {
          if (!integer || *f.total_digits == 0)
            throw std::invalid_argument(error + "totalDigits");
          checks.push_back("xb::decimal_digits(v).total <= " +
                           std::to_string(*f.total_digits) + "ULL");
        }
        if (!f.enumeration.empty()) {
          std::string test;
          for (const auto& option : f.enumeration) {
            if (!test.empty()) test += " || ";
            test += "v == " + (ascii ? text_literal(option)
                                     : number(option, "enumeration"));
          }
          checks.push_back(std::move(test));
        }
        auto length = [&](const auto& value, const char* facet,
                          const char* op) {
          if (!value) return;
          if (!(ascii || binary)) throw std::invalid_argument(error + facet);
          checks.push_back("v.size() " + std::string(op) + " " +
                           std::to_string(*value) + "ULL");
        };
        length(f.length, "length", "==");
        length(f.min_length, "minLength", ">=");
        length(f.max_length, "maxLength", "<=");
        auto bound = [&](const auto& value, const char* facet, const char* op) {
          if (value)
            checks.push_back("v " + std::string(op) + " " +
                             number(*value, facet));
        };
        bound(f.min_inclusive, "minInclusive", ">=");
        bound(f.max_inclusive, "maxInclusive", "<=");
        bound(f.min_exclusive, "minExclusive", ">");
        bound(f.max_exclusive, "maxExclusive", "<");
      }
    };
  } // namespace detail

  template <class Message, class Defaults>
  field_checks
  compile_field_checks(const schema_set& schemas, const qname& target,
                       const Message& message, const resolved_layout& layout,
                       const Defaults& defaults) {
    field_checks checks;
    const detail::field_source<Message> source{message};
    for (const auto& [field, type] : detail::field_types(schemas, target)) {
      const auto* st = schemas.find_simple_type(type);
      if (!st) continue;
      auto rf = std::ranges::find(layout.fields, field, &resolved_field::name);
      const auto steps = restriction_chain(schemas, *st);
      const auto& base = steps.back()->base_type_name();
      const auto& name = base.local_name();
      const bool unsign = name == "unsignedByte" || name == "unsignedShort" ||
                          name == "unsignedInt" || name == "unsignedLong";
      const bool integer = unsign || name == "byte" || name == "short" ||
                           name == "int" || name == "long";
      const auto error =
          layout.message_name + "." + field + ": cannot enforce XSD ";
      const bool fixed =
          base.namespace_uri() == namespace_uri::xsd && layout.is_fixed &&
          rf != layout.fields.end() && rf->offset_bits &&
          rf->category == field_category::data && *rf->offset_bits % 8 == 0 &&
          rf->width_bits > 0 && rf->width_bits % 8 == 0;
      const auto storage =
          fixed ? source.field_return_type(*rf, defaults) : std::string{};
      const bool numeric =
          fixed && integer &&
          (rf->width_bits == 8 || rf->width_bits == 16 ||
           rf->width_bits == 32 || rf->width_bits == 64) &&
          storage == (unsign ? detail::uint_type_for_width(rf->width_bits)
                             : detail::int_type_for_width(rf->width_bits));
      const bool ascii = name == "string" && storage == "std::string_view" &&
                         detail::ascii_field(message, field);
      const bool binary = (name == "hexBinary" || name == "base64Binary") &&
                          storage == "std::span<const std::byte>";
      const detail::representation rep{numeric, unsign, ascii, binary, error};
      std::vector<std::string> tests;
      for (const auto* step : steps)
        rep.append(*step, tests);
      if (!tests.empty()) {
        if (ascii)
          tests.emplace_back("[](auto text) { for (unsigned char c : text) if "
                             "(c > 127 || (c < 32 && c != 9 && c != 10 && c != "
                             "13)) return false; return true; }(v)");
        if (binary)
          tests.push_back("v.size() == " + std::to_string(rf->width_bits / 8) +
                          "ULL");
        checks.emplace(field, std::move(tests));
      }
    }
    return checks;
  }
} // namespace xb::wire
