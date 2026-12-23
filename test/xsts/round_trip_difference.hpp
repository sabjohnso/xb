#pragma once

#include "suite/xml_difference.hpp"

#include <xb/validation/validator.hpp>
#include <xb/value_namespaces.hpp>

#include <sstream>

namespace xb::xsts {

  // The two documents have already passed validation. Replay their events
  // without generated bindings, using the type selected by the grammar to
  // compare lexical forms. Keep mixed and untyped content verbatim.
  inline std::string
  round_trip_difference(const validation::grammar& grammar,
                        const std::string& original,
                        const std::string& written) {
    struct value {
      std::string text;
      value_namespaces namespaces;
    };

    std::map<std::string, value> expected;
    using events = std::vector<xml_test::event>;
    const auto read = [&](const std::string& xml, bool recording) {
      validation::throw_on_first_error errors;
      const std::string* path = nullptr;
      events* output = nullptr;
      validation::validator checker(
          grammar, errors,
          [&](const validation::simple_type_checker& type,
              const qname* attribute, std::string_view text,
              const validation::namespace_resolver& resolve) {
            const auto key =
                *path +
                (attribute ? "/@" + xml_test::expanded(*attribute) : "/text()");
            // Only the prefixes used in the lexical form can affect its value.
            // The reader's namespace scope ends when it leaves this element.
            bool equal = recording;
            if (recording) {
              auto& saved = expected[key];
              saved.text = text;
              std::istringstream tokens(saved.text);
              for (std::string token; tokens >> token;) {
                const auto colon = token.find(':');
                const auto prefix = colon == token.npos
                                        ? std::string{}
                                        : token.substr(0, colon);
                saved.namespaces.bindings.emplace(prefix, resolve(prefix));
              }
            } else if (const auto it = expected.find(key);
                       it != expected.end()) {
              const auto& saved = it->second;
              equal = type.same_value_resolved(
                  saved.text, std::cref(saved.namespaces), text, resolve);
            }

            // Keep the slot even for a supplied default or an empty value.
            // Mark compared values independently of their lexical spelling.
            if (attribute) {
              output->back().attributes.at(xml_test::expanded(*attribute)) =
                  equal ? "equal" : "different";
            } else {
              if (output->back().path != key) output->push_back({key, {}, {}});
              output->back().text = equal ? "equal" : "different";
            }
          });
      auto result = xml_test::events(xml, [&](const xml_reader& reader,
                                              const std::string& current,
                                              events& observed) {
        path = &current;
        output = &observed;
        // The suite supplies the grammar. Schema discovery hints do not
        // participate in the instance's application data.
        if (reader.node_type() == xml_node_type::start_element) {
          auto& attrs = observed.back().attributes;
          attrs.erase(
              "{http://www.w3.org/2001/XMLSchema-instance}schemaLocation");
          attrs.erase("{http://www.w3.org/2001/"
                      "XMLSchema-instance}noNamespaceSchemaLocation");
        }
        checker.on_event(reader);
        return !checker.element_only();
      });
      checker.on_end_of_document();
      return result;
    };
    const auto left = read(original, true);
    return xml_test::difference(left, read(written, false));
  }
} // namespace xb::xsts
