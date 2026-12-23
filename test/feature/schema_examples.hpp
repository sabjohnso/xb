#pragma once

#include <random>
#include <string>
#include <utility>
#include <vector>

namespace xml_test {
  // Keep a particle and one fragment for each generated document together.
  // Removing a particle then shrinks the schema and all its values in lockstep.
  struct column {
    std::string declaration;
    std::string dependency;
    std::vector<std::string> contents;
  };

  struct example {
    std::vector<column> columns;
    std::vector<std::string> attributes;

    static constexpr auto start =
        R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema" targetNamespace="urn:records" xmlns="urn:records" elementFormDefault="qualified">)";

    std::string
    dependencies() const {
      std::string text;
      for (const auto& col : columns)
        text += col.dependency;
      return text;
    }

    std::string
    roots() const {
      std::string text = R"(<xs:complexType name="Record"><xs:sequence>)";
      for (const auto& col : columns)
        text += col.declaration;
      return text +
             R"(</xs:sequence><xs:attribute name="key" type="xs:string"/></xs:complexType>
        <xs:element name="record" type="Record"/>
        <xs:element name="copy" type="Record"/>
        <xs:element name="abstract" type="Record" abstract="true"/>)";
    }

    std::string
    schema() const {
      return start + dependencies() + roots() + "</xs:schema>";
    }

    std::vector<std::string>
    parts(bool reverse) const {
      std::vector<std::string> docs = {start + roots() + "</xs:schema>",
                                       start + dependencies() + "</xs:schema>"};
      if (reverse) std::swap(docs[0], docs[1]);
      return docs;
    }

    std::vector<std::pair<std::string, std::string>>
    documents() const {
      std::vector<std::pair<std::string, std::string>> docs;
      for (std::size_t row = 0; row < attributes.size(); ++row) {
        std::string content;
        for (const auto& col : columns)
          content += col.contents.at(row);
        for (const std::string root : {"record", "copy"})
          docs.emplace_back(root, "<" + root + " xmlns='urn:records'" +
                                      attributes[row] + ">" + content + "</" +
                                      root + ">");
      }
      return docs;
    }

    example
    without_column(std::size_t index) const {
      auto copy = *this;
      copy.columns.erase(copy.columns.begin() + index);
      return copy;
    }

    example
    only_row(std::size_t index) const {
      auto copy = *this;
      copy.attributes = {attributes.at(index)};
      for (auto& col : copy.columns)
        col.contents = {col.contents.at(index)};
      return copy;
    }
  };

  inline example
  generate_example(std::mt19937& engine, unsigned width) {
    example result{{}, {"", " key=''", " key='x'", " key='a&amp;b'"}};
    for (unsigned i = 0; i < width; ++i) {
      const std::string name = "field" + std::to_string(i);
      const bool integer = engine() % 2;
      const bool repeated = engine() % 2;
      const bool required = engine() % 2;
      column col;
      const auto scalar = integer ? "xs:int" : "xs:string";
      const std::string node = "Node" + std::to_string(i);
      const std::string leaf = "Leaf" + std::to_string(i);
      const bool nested = (i % 2 == 0);
      const bool choice = nested && (engine() % 2);
      const std::string occurs =
          " minOccurs='" + std::string(required ? "1" : "0") + "' maxOccurs='" +
          (repeated ? "unbounded" : "1") + "'";
      col.declaration = "<xs:element name='" + name + "' type='" +
                        (nested ? node : scalar) + "'" + occurs + "/>";
      if (nested) {
        const std::string group = choice ? "choice" : "sequence";
        col.dependency =
            "<xs:complexType name='" + node + "'><xs:" + group +
            "><xs:element name='value' type='" + leaf + "'/>" +
            (choice ? "<xs:element name='other' type='" + leaf + "'/>" : "") +
            "</xs:" + group + "></xs:complexType>" + "<xs:simpleType name='" +
            leaf + "'><xs:restriction base='" + scalar + "'/></xs:simpleType>";
      }
      for (std::size_t row = 0; row < result.attributes.size(); ++row) {
        const unsigned count =
            (!required && !row) ? 0 : (repeated ? 1 + engine() % 3 : 1);
        std::string content;
        for (unsigned j = 0; j < count; ++j) {
          const std::string text =
              integer ? std::to_string(int(engine() % 101) - 50)
                      : (row ? "a&amp;b" : "");
          const std::string tag = choice && (row + j) % 2 ? "other" : "value";
          const auto body =
              nested ? "<" + tag + ">" + text + "</" + tag + ">" : text;
          content += "<" + name + ">" + body + "</" + name + ">";
        }
        col.contents.push_back(content);
      }
      result.columns.push_back(std::move(col));
    }
    return result;
  }
} // namespace xml_test
