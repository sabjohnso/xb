#include "rng_internal.hpp"
#include <xb/namespace_uri.hpp>
#include <xb/validation/simple_type_checker.hpp>

#include <algorithm>
#include <map>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace xb::rng {
  namespace {
    constexpr auto xmlns_uri = "http://www.w3.org/2000/xmlns";

    // Section 4.16 applies even to unreachable definitions.
    void
    check_name(const name_class& nc, bool attr, const source_location& loc,
               bool exclude_any = false, bool exclude_ns = false) {
      if (nc.holds<specific_name>()) {
        auto& n = nc.get<specific_name>();
        if (attr &&
            ((n.ns.empty() && n.local_name == "xmlns") || n.ns == xmlns_uri))
          invalid("reserved xmlns attribute", loc);
      } else if (nc.holds<choice_name_class>()) {
        auto& c = nc.get<choice_name_class>();
        check_name(*c.left, attr, loc, exclude_any, exclude_ns);
        check_name(*c.right, attr, loc, exclude_any, exclude_ns);
      } else if (nc.holds<any_name_nc>()) {
        if (exclude_any) invalid("anyName inside wildcard except", loc);
        if (auto& e = nc.get<any_name_nc>().except)
          check_name(*e, attr, loc, true, false);
      } else {
        auto& n = nc.get<ns_name_nc>();
        if (exclude_ns) invalid("nsName inside nsName except", loc);
        if (attr && n.ns == xmlns_uri) invalid("reserved xmlns namespace", loc);
        if (n.except) check_name(*n.except, attr, loc, true, true);
      }
    }

    void
    datatype(const std::string& lib, const std::string& type, bool params,
             const source_location& loc) {
      if (lib.empty()) {
        if (type != "string" && type != "token")
          invalid("unknown built-in datatype " + type, loc);
        if (params) invalid("built-in datatype does not allow parameters", loc);
      } else if (lib == namespace_uri::xsd_datatypes ||
                 lib == namespace_uri::xsd) {
        if (!validation::is_builtin_simple_type(
                qname(namespace_uri::xsd, type)))
          invalid("unknown XSD datatype " + type, loc);
      } else
        throw std::runtime_error("unsupported RELAX NG datatype library " +
                                 lib);
    }

    bool
    matches(const name_class& nc, const specific_name& n) {
      if (nc.holds<specific_name>()) {
        auto& s = nc.get<specific_name>();
        return s.ns == n.ns && s.local_name == n.local_name;
      }
      if (nc.holds<choice_name_class>()) {
        auto& c = nc.get<choice_name_class>();
        return matches(*c.left, n) || matches(*c.right, n);
      }
      if (nc.holds<any_name_nc>()) {
        auto& e = nc.get<any_name_nc>().except;
        return !e || !matches(*e, n);
      }
      auto& s = nc.get<ns_name_nc>();
      return s.ns == n.ns && (!s.except || !matches(*s.except, n));
    }

    // Membership can change only at a named QName or namespace boundary.
    // An empty local name represents all other local names in a namespace.
    void
    boundaries(const name_class& nc, std::vector<specific_name>& out) {
      if (nc.holds<specific_name>())
        out.push_back(nc.get<specific_name>());
      else if (nc.holds<choice_name_class>()) {
        auto& c = nc.get<choice_name_class>();
        boundaries(*c.left, out);
        boundaries(*c.right, out);
      } else if (nc.holds<ns_name_nc>()) {
        auto& n = nc.get<ns_name_nc>();
        out.push_back({n.ns, ""});
        if (n.except) boundaries(*n.except, out);
      } else if (auto& e = nc.get<any_name_nc>().except)
        boundaries(*e, out);
    }

    bool
    infinite(const name_class& nc) {
      if (nc.holds<choice_name_class>()) {
        auto& c = nc.get<choice_name_class>();
        return infinite(*c.left) || infinite(*c.right);
      }
      return !nc.holds<specific_name>();
    }

    bool
    overlap(const name_class& a, const name_class& b) {
      if (a.holds<specific_name>()) return matches(b, a.get<specific_name>());
      if (b.holds<specific_name>()) return matches(a, b.get<specific_name>());
      std::vector<specific_name> samples;
      boundaries(a, samples);
      boundaries(b, samples);
      std::string other;
      while (
          std::ranges::any_of(samples, [&](auto& n) { return n.ns == other; }))
        other += '_';
      samples.push_back({other, ""});
      return std::ranges::any_of(
          samples, [&](auto& n) { return matches(a, n) && matches(b, n); });
    }

    using classes = std::unordered_set<const name_class*>;

    bool
    intersect(const classes& a, const classes& b) {
      return std::ranges::any_of(a, [&](auto x) {
        return std::ranges::any_of(b, [&](auto y) { return overlap(*x, *y); });
      });
    }

    enum class content { empty, complex, simple };

    struct summary {
      content type = content::empty;
      bool text = false;
      classes elements, attributes;
    };

    enum class place { start, element, attribute, list, except };

    struct context {
      place where;
      bool repeated = false;
      bool grouped = false;
      auto
      operator<=>(const context&) const = default;
    };

    // Sections 7.1-7.4. Follow aliases in their use context. Each element
    // starts a fresh context, even on a recursive path.
    struct restrictions {
      std::unordered_map<std::string, const pattern*> defs;
      std::unordered_set<const pattern*> checked;
      std::map<std::pair<std::string, context>, summary> cache;

      summary
      check(const pattern& p, context c) {
        if (p.holds<ref_pattern>()) {
          auto& name = p.get<ref_pattern>().name;
          auto key = std::pair{name, c};
          if (auto it = cache.find(key); it != cache.end()) return it->second;
          auto result = check(*defs.at(name), c);
          cache.emplace(key, result);
          return result;
        }
        if (p.holds<not_allowed_pattern>()) return {};
        if (p.holds<choice_pattern>())
          return pair(p.get<choice_pattern>(), c, p.location);
        if (c.where == place::start && !p.holds<element_pattern>())
          invalid("prohibited pattern inside start", p.location);
        if (c.where == place::except && !p.holds<data_pattern>() &&
            !p.holds<value_pattern>())
          invalid("prohibited pattern inside except", p.location);
        if (c.where == place::list &&
            (p.holds<element_pattern>() || p.holds<attribute_pattern>() ||
             p.holds<text_pattern>() || p.holds<interleave_pattern>() ||
             p.holds<list_pattern>()))
          invalid("prohibited pattern inside list", p.location);
        if (c.where == place::attribute &&
            (p.holds<element_pattern>() || p.holds<attribute_pattern>()))
          invalid("prohibited pattern inside attribute", p.location);

        if (p.holds<element_pattern>()) {
          auto& e = p.get<element_pattern>();
          if (checked.insert(&p).second && e.content)
            check(*e.content, {place::element});
          return {content::complex, false, {&e.name}, {}};
        }
        if (p.holds<attribute_pattern>()) {
          auto& a = p.get<attribute_pattern>();
          if (c.grouped)
            invalid("attribute in repeated group or interleave", p.location);
          if (!c.repeated && infinite(a.name))
            invalid("infinite attribute name class must repeat", p.location);
          if (a.content) check(*a.content, {place::attribute});
          return {content::empty, false, {}, {&a.name}};
        }
        if (p.holds<group_pattern>())
          return pair(p.get<group_pattern>(), c, p.location);
        if (p.holds<interleave_pattern>())
          return pair(p.get<interleave_pattern>(), c, p.location);
        if (p.holds<one_or_more_pattern>()) {
          c.repeated = true;
          auto result = check(*p.get<one_or_more_pattern>().content, c);
          if (c.where != place::list && result.type == content::simple)
            invalid("repeated string sequence", p.location);
          return result;
        }
        if (p.holds<empty_pattern>()) return {};
        if (p.holds<text_pattern>()) return {content::complex, true, {}, {}};
        if (p.holds<list_pattern>())
          check(*p.get<list_pattern>().content, {place::list});
        if (p.holds<data_pattern>()) {
          if (auto& except = p.get<data_pattern>().except)
            check(*except, {place::except});
        }
        return {content::simple, false, {}, {}};
      }

      template <class T>
      summary
      pair(const T& n, context c, const source_location& loc) {
        constexpr bool choice = std::is_same_v<T, choice_pattern>;
        constexpr bool interleave = std::is_same_v<T, interleave_pattern>;
        if (c.repeated && !choice) c.grouped = true;
        auto a = check(*n.left, c);
        auto b = check(*n.right, c);
        auto type = std::max(a.type, b.type);
        if (!choice) {
          if (c.where != place::list && type == content::simple &&
              std::min(a.type, b.type) != content::empty)
            invalid("prohibited string sequence", loc);
          if (intersect(a.attributes, b.attributes))
            invalid("duplicate attribute", loc);
          if (interleave && intersect(a.elements, b.elements))
            invalid("overlapping interleave element names", loc);
          if (interleave && a.text && b.text)
            invalid("interleaved text on both sides", loc);
        }
        a.type = type;
        a.text |= b.text;
        a.elements.merge(b.elements);
        a.attributes.merge(b.attributes);
        return a;
      }
    };
  } // namespace

  void
  check_local(const pattern& p) {
    if (p.holds<element_pattern>())
      check_name(p.get<element_pattern>().name, false, p.location);
    if (p.holds<attribute_pattern>())
      check_name(p.get<attribute_pattern>().name, true, p.location);
    if (p.holds<data_pattern>()) {
      auto& d = p.get<data_pattern>();
      datatype(d.datatype_library, d.type, !d.params.empty(), p.location);
    }
    if (p.holds<value_pattern>()) {
      auto& v = p.get<value_pattern>();
      datatype(v.datatype_library, v.type, false, p.location);
    }
  }

  void
  check_restrictions(const grammar_pattern& g) {
    restrictions r;
    for (auto& d : g.defines)
      r.defs.emplace(d.name, d.body.get());
    r.check(*g.start, {place::start});
  }
} // namespace xb::rng
