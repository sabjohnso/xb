#include <xb/expat_reader.hpp>
#include <xb/namespace_uri.hpp>
#include <xb/rng_parser.hpp>

#include "rng_internal.hpp"
#include "xml_names.hpp"

#include <algorithm>
#include <cctype>

namespace xb {
  namespace {
    using namespace rng;

    std::string
    trim(std::string text) {
      text.erase(text.find_last_not_of(" \t\r\n") + 1);
      return text.erase(0, text.find_first_not_of(" \t\r\n"));
    }

    // RELAX NG 3, 4.1-4.10. Context is inherited only along the XML tree.
    struct context {
      std::string ns, library, base;
    };

    bool
    valid_library(const std::string& uri) {
      if (uri.empty()) return true;
      auto colon = uri.find(':');
      if (colon == std::string::npos || colon + 1 == uri.size() ||
          !std::isalpha(static_cast<unsigned char>(uri.front())) ||
          uri.find('#') != std::string::npos)
        return false;
      for (std::size_t i = 0; i < colon; ++i)
        if (!std::isalnum(static_cast<unsigned char>(uri[i])) &&
            std::string_view("+.-").find(uri[i]) == std::string_view::npos)
          return false;
      for (auto i = uri.find('%'); i != std::string::npos;
           i = uri.find('%', i + 3))
        if (i + 2 >= uri.size() ||
            !std::isxdigit(static_cast<unsigned char>(uri[i + 1])) ||
            !std::isxdigit(static_cast<unsigned char>(uri[i + 2])))
          return false;
      return true;
    }

    struct parser {
      xml_reader& r;
      std::string uri;

      [[noreturn]] void
      error(const std::string& message) const {
        throw std::runtime_error(
            "rng_parser: " + position({uri, r.line(), r.column()}) + message);
      }

      std::optional<std::string>
      attr(const std::string& key) const {
        auto v = find_attribute(r, qname("", key));
        if (v) return std::string(*v);
        return {};
      }

      std::string
      required(const std::string& key) const {
        auto v = attr(key);
        if (v) return *v;
        error("missing required attribute " + key + " on " +
              r.name().local_name());
      }

      // The XML syntax of RELAX NG 3 references XML 1.0 Second Edition.
      // The shared NCName check follows Fifth Edition. For non-ASCII names
      // also require the XML reader to accept the name as markup.
      void
      check_xml_name(std::string_view name) const {
        if (std::ranges::any_of(name,
                                [](unsigned char c) { return c >= 128; })) {
          try {
            expat_reader probe("<" + std::string(name) + "/>");
            probe.read();
          } catch (const std::runtime_error&) {
            error("invalid XML 1.0 Second Edition name " + std::string(name));
          }
        }
      }

      std::string
      ncname(const std::string& key) const {
        auto name = trim(required(key));
        if (is_ncname(name)) {
          check_xml_name(name);
          return name;
        }
        error("invalid NCName " + name);
      }

      std::string
      href(const context& ctx) const {
        auto value = required("href");
        if (value.find('#') != std::string::npos) error("fragment in href");
        return resolve_href(ctx.base, value);
      }

      context
      enter(context c) const {
        const auto& tag = r.name().local_name();
        for (std::size_t i = 0; i < r.attribute_count(); ++i) {
          const auto& name = r.attribute_name(i);
          auto& key = name.local_name();
          auto value = std::string(r.attribute_value(i));
          if (name.namespace_uri() == namespace_uri::rng)
            error("unexpected attribute " + key);
          if (!name.namespace_uri().empty()) {
            if (name.namespace_uri() == namespace_uri::xml && key == "base")
              c.base = resolve_href(c.base, value);
          } else if (key == "ns")
            c.ns = value;
          else if (key == "datatypeLibrary") {
            if (!valid_library(value)) error("invalid datatypeLibrary URI");
            c.library = value;
          } else if (!((key == "name" &&
                        (tag == "element" || tag == "attribute" ||
                         tag == "ref" || tag == "parentRef" ||
                         tag == "define" || tag == "param")) ||
                       (key == "type" && (tag == "data" || tag == "value")) ||
                       (key == "combine" &&
                        (tag == "start" || tag == "define")) ||
                       (key == "href" &&
                        (tag == "externalRef" || tag == "include"))))
            error("unexpected attribute " + key + " on " + tag);
        }
        return c;
      }

      // Every child parser leaves the cursor at its own end tag.
      bool
      child() {
        while (r.read()) {
          if (r.node_type() == xml_node_type::end_element) return false;
          if (r.node_type() == xml_node_type::characters) {
            if (r.text().find_first_not_of(" \t\r\n") != std::string_view::npos)
              error("unexpected text");
          } else if (r.name().namespace_uri() == namespace_uri::rng)
            return true;
          else {
            auto depth = r.depth();
            while (r.read() && !(r.node_type() == xml_node_type::end_element &&
                                 r.depth() == depth)) {}
          }
        }
        error("unterminated element");
      }

      std::string
      text() {
        std::string value;
        while (r.read()) {
          if (r.node_type() == xml_node_type::end_element) return value;
          if (r.node_type() != xml_node_type::characters)
            error("expected text only");
          value += r.text();
        }
        error("unterminated text");
      }

      specific_name
      named(const std::string& value, std::string ns) {
        auto parts = split_qname(value);
        if (!parts) error("invalid QName " + value);
        check_xml_name(parts->local);
        if (parts->prefix) {
          check_xml_name(*parts->prefix);
          ns = *parts->prefix == "xml"
                   ? namespace_uri::xml
                   : r.namespace_uri_for_prefix(*parts->prefix);
          if (ns.empty()) error("undeclared prefix in " + value);
        }
        return {ns, std::string(parts->local)};
      }

      std::unique_ptr<name_class>
      names(const context& c) {
        std::unique_ptr<name_class> result;
        while (child()) {
          auto next = make_name_class(parse_name(c));
          if (result)
            next = make_name_class(
                choice_name_class{std::move(result), std::move(next)});
          result = std::move(next);
        }
        if (!result) error("requires a name class");
        return result;
      }

      name_class
      parse_name(const context& parent) {
        auto c = enter(parent);
        auto tag = r.name().local_name();
        if (tag == "name") return named(trim(text()), c.ns);
        if (tag == "choice") return std::move(*names(c));
        if (tag != "anyName" && tag != "nsName") error("expected name class");
        std::unique_ptr<name_class> except;
        if (child()) {
          if (r.name().local_name() != "except")
            error("expected name class except");
          except = names(enter(c));
          if (child()) error("duplicate name class except");
        }
        if (tag == "anyName") return any_name_nc{std::move(except)};
        return ns_name_nc{c.ns, std::move(except)};
      }

      using ptr = std::unique_ptr<pattern>;

      ptr
      children(const context& c, const std::string& kind = "group") {
        std::vector<ptr> all;
        while (child())
          all.push_back(parse(c));
        if (all.empty()) error(kind + " requires content");
        if (kind == "single" && all.size() != 1) error("expected one pattern");
        auto out = std::move(all.back());
        all.pop_back();
        while (!all.empty()) {
          auto left = std::move(all.back());
          all.pop_back();
          if (kind == "choice")
            out = make_pattern(choice_pattern{std::move(left), std::move(out)});
          else if (kind == "interleave")
            out = make_pattern(
                interleave_pattern{std::move(left), std::move(out)});
          else
            out = make_pattern(group_pattern{std::move(left), std::move(out)});
        }
        return out;
      }

      ptr
      element(const context& c, bool attribute) {
        auto name = attr("name");
        std::unique_ptr<name_class> nc;
        if (name)
          nc = make_name_class(
              named(trim(*name), attribute ? attr("ns").value_or("") : c.ns));
        else if (child())
          nc = make_name_class(parse_name(c));
        else
          error("missing name class");
        if (attribute) {
          ptr body;
          if (child()) {
            body = parse(c);
            if (child()) error("attribute allows only one pattern");
          } else
            body = make_pattern(text_pattern{});
          return make_pattern(
              attribute_pattern{std::move(*nc), std::move(body)});
        }
        return make_pattern(element_pattern{std::move(*nc), children(c)});
      }

      combine_method
      combine() {
        auto method = attr("combine");
        if (!method) return combine_method::none;
        if (trim(*method) == "choice") return combine_method::choice;
        if (trim(*method) == "interleave") return combine_method::interleave;
        error("invalid combine");
      }

      void
      components(const context& parent, grammar_pattern& g,
                 bool overrides = false) {
        while (child()) {
          auto c = enter(parent);
          auto tag = r.name().local_name();
          if (tag == "start") {
            auto method = combine();
            add_start(g, children(c, "single"),
                      {method, method == combine_method::none});
          } else if (tag == "define") {
            g.defines.push_back({ncname("name"), combine(), children(c)});
          } else if (tag == "div")
            components(c, g, overrides);
          else if (tag == "include" && !overrides) {
            auto path = href(c);
            grammar_pattern body;
            components(c, body, true);
            g.includes.push_back({path, c.ns, std::move(body.defines),
                                  std::move(body.start), body.combination});
          } else
            error("unexpected grammar component " + tag);
        }
      }

      ptr
      data(const context& c) {
        data_pattern dp{c.library, ncname("type"), {}, nullptr};
        while (child()) {
          auto local = enter(c);
          auto tag = r.name().local_name();
          if (dp.except) error("unexpected child after except");
          if (tag == "param")
            dp.params.push_back({ncname("name"), text()});
          else if (tag == "except")
            dp.except = children(local, "choice");
          else
            error("unexpected child of data");
        }
        return make_pattern(std::move(dp));
      }

      ptr
      body(const context& c, const std::string& tag) {
        if (tag == "element" || tag == "attribute")
          return element(c, tag == "attribute");
        if (tag == "grammar") {
          grammar_pattern g;
          components(c, g);
          return make_pattern(std::move(g));
        }
        if (tag == "group" || tag == "interleave" || tag == "choice")
          return children(c, tag);
        if (tag == "optional")
          return make_pattern(optional_pattern{children(c)});
        if (tag == "oneOrMore")
          return make_pattern(one_or_more_pattern{children(c)});
        if (tag == "zeroOrMore")
          return make_pattern(zero_or_more_pattern{children(c)});
        if (tag == "mixed") return make_pattern(mixed_pattern{children(c)});
        if (tag == "list") return make_pattern(list_pattern{children(c)});
        if (tag == "data") return data(c);
        if (tag == "value") {
          bool typed = attr("type").has_value();
          return make_pattern(value_pattern{typed ? c.library : "",
                                            typed ? ncname("type") : "token",
                                            text(), c.ns});
        }
        ptr leaf;
        if (tag == "empty")
          leaf = make_pattern(empty_pattern{});
        else if (tag == "text")
          leaf = make_pattern(text_pattern{});
        else if (tag == "notAllowed")
          leaf = make_pattern(not_allowed_pattern{});
        else if (tag == "ref")
          leaf = make_pattern(ref_pattern{ncname("name")});
        else if (tag == "parentRef")
          leaf = make_pattern(parent_ref_pattern{ncname("name")});
        else if (tag == "externalRef")
          leaf = make_pattern(external_ref_pattern{href(c), c.ns});
        else
          error("unknown pattern " + tag);
        if (child()) error("unexpected child of " + tag);
        return leaf;
      }

      ptr
      parse(const context& parent) {
        source_location loc{uri, r.line(), r.column()};
        auto result = body(enter(parent), std::string(r.name().local_name()));
        if (!result->location.line) result->location = std::move(loc);
        return result;
      }
    };
  } // namespace

  rng::pattern
  rng_xml_parser::parse(xml_reader& reader, const std::string& base_uri,
                        const std::string& inherited_ns) {
    parser p{reader, base_uri};
    while (reader.read()) {
      if (reader.node_type() == xml_node_type::start_element) {
        if (reader.name().namespace_uri() != namespace_uri::rng)
          p.error("unexpected root namespace");
        auto result = p.parse({inherited_ns, "", ""});
        while (reader.read()) {}
        return std::move(*result);
      }
    }
    p.error("no root element found");
  }
} // namespace xb
