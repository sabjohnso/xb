#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_parser.hpp>
#include <xb/rng_simplify.hpp>

#include "rng_internal.hpp"

#include <algorithm>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

namespace xb {
  namespace rng {
    // Keep scheme and authority separate from path dot-segment removal.
    std::string
    resolve_href(const std::string& base, const std::string& href) {
      if (href.empty()) return base;
      auto path = base.substr(0, base.find_first_of("?#"));
      auto scheme = href.find(':');
      if (scheme < href.find_first_of("/?"))
        path = href;
      else if (href.starts_with("//"))
        path = base.substr(0, base.find(':') + 1) + href;
      else if (href.front() == '?')
        return path + href;
      else {
        auto authority = path.find("://");
        auto slash =
            authority == std::string::npos ? 0 : path.find('/', authority + 3);
        if (href.front() == '/')
          path = path.substr(0, slash) + href;
        else if (slash == std::string::npos)
          path += "/" + href;
        else
          path = path.substr(0, path.rfind('/') + 1) + href;
      }
      auto authority = path.find("://");
      auto start =
          authority == std::string::npos ? 0 : path.find('/', authority + 3);
      if (start == std::string::npos) return path;
      auto end = path.find('?', start);
      auto normalized = std::filesystem::path(path.substr(start, end - start))
                            .lexically_normal()
                            .generic_string();
      return path.substr(0, start) + normalized +
             (end == std::string::npos ? "" : path.substr(end));
    }
  } // namespace rng

  namespace {
    using namespace rng;
    using ptr = std::unique_ptr<pattern>;
    using names = std::unordered_set<std::string>;
    using scope = std::unordered_map<std::string, std::string>;

    template <class F>
    void
    children(pattern& p, F visit) {
      std::visit(
          [&](auto& n) {
            if constexpr (requires { n.content; }) {
              if (n.content) visit(n.content);
            } else if constexpr (requires { n.left; }) {
              visit(n.left);
              visit(n.right);
            } else if constexpr (requires { n.except; }) {
              if (n.except) visit(n.except);
            }
          },
          p.data());
    }

    void
    append(std::vector<define>& out, std::vector<define>& in) {
      std::move(in.begin(), in.end(), std::back_inserter(out));
    }

    void
    include(grammar_pattern& target, grammar_pattern& source,
            include_directive& inc) {
      if (inc.start_override) {
        if (!source.start) invalid("include overrides absent start");
        add_start(target, std::move(inc.start_override), inc.combination);
      } else if (source.start)
        add_start(target, std::move(source.start), source.combination);
      names replaced;
      for (auto& d : inc.overrides)
        replaced.insert(d.name);
      names found;
      for (auto& d : source.defines) {
        if (replaced.contains(d.name))
          found.insert(d.name);
        else
          target.defines.push_back(std::move(d));
      }
      if (found != replaced) invalid("include overrides absent definition");
      append(target.defines, inc.overrides);
    }

    // Sections 4.5-4.7. Only ancestors are active, so siblings may reuse a URI.
    struct resources {
      const rng_file_resolver& resolver;
      names active;

      ptr
      load(const std::string& href, const std::string& ns,
           const std::string& base) {
        auto uri = resolve_href(base, href);
        if (!active.insert(uri).second) invalid("resource cycle at " + uri);
        if (!resolver)
          throw std::runtime_error("no RELAX NG resolver for " + uri);
        auto text = resolver(uri);
        ptr p;
        if (uri.ends_with(".rnc")) {
          p = make_pattern(rng_compact_parser{}.parse(text, uri, ns));
        } else {
          expat_reader reader(text);
          p = make_pattern(rng_xml_parser{}.parse(reader, uri, ns));
        }
        expand(p, uri);
        active.erase(uri);
        return p;
      }

      void
      expand(ptr& p, const std::string& base) {
        if (p->location.uri.empty()) p->location.uri = base;
        if (p->holds<external_ref_pattern>()) {
          auto& ref = p->get<external_ref_pattern>();
          p = load(ref.href, ref.ns, base);
        } else if (p->holds<grammar_pattern>()) {
          auto& g = p->get<grammar_pattern>();
          if (g.start) expand(g.start, base);
          for (auto& d : g.defines)
            expand(d.body, base);
          for (auto& inc : g.includes) {
            if (inc.start_override) expand(inc.start_override, base);
            for (auto& d : inc.overrides)
              expand(d.body, base);
            auto other = load(inc.href, inc.ns, base);
            if (!other->holds<grammar_pattern>())
              invalid("include requires a grammar");
            include(g, other->get<grammar_pattern>(), inc);
          }
          g.includes.clear();
        } else
          children(*p, [&](ptr& child) { expand(child, base); });
      }
    };

    void
    merge_combines(std::vector<define>& defs) {
      std::unordered_map<std::string, std::size_t> first;
      std::vector<define> merged;
      names plain;
      for (auto& d : defs) {
        if (d.combine == combine_method::none && !plain.insert(d.name).second)
          invalid("duplicate definition without combine: " + d.name,
                  d.body->location);
        auto [it, inserted] = first.emplace(d.name, merged.size());
        if (inserted)
          merged.push_back(std::move(d));
        else {
          auto& old = merged[it->second];
          if (old.combine == combine_method::none) old.combine = d.combine;
          if (d.combine != combine_method::none && d.combine != old.combine)
            invalid("conflicting combine: " + d.name, d.body->location);
          if (old.combine == combine_method::choice)
            old.body = make_pattern(
                choice_pattern{std::move(old.body), std::move(d.body)});
          else
            old.body = make_pattern(
                interleave_pattern{std::move(old.body), std::move(d.body)});
        }
      }
      defs = std::move(merged);
    }

    // Section 4.18. Allocate all names before resolving forward references.
    // Keep top-level definition names stable for consumers of the pattern tree.
    struct flatten {
      std::vector<define> definitions;
      names used;
      std::size_t serial = 0;

      void
      bind(ptr& p, const scope& local, const scope* parent) {
        check_local(*p);
        if (p->holds<grammar_pattern>()) {
          auto nested = std::move(p->get<grammar_pattern>());
          grammar(nested, &local);
          p = std::move(nested.start);
        } else if (p->holds<ref_pattern>() || p->holds<parent_ref_pattern>()) {
          bool outer = p->holds<parent_ref_pattern>();
          auto& name = outer ? p->get<parent_ref_pattern>().name
                             : p->get<ref_pattern>().name;
          auto table = outer ? parent : &local;
          if (!table || !table->contains(name))
            invalid(std::string("undefined ") +
                        (outer ? "parentRef " : "ref ") + name,
                    p->location);
          p->data() = ref_pattern{table->at(name)};
        } else
          children(*p, [&](ptr& child) { bind(child, local, parent); });
      }

      void
      grammar(grammar_pattern& g, const scope* parent) {
        if (!g.start) invalid("grammar missing start");
        merge_combines(g.defines);
        scope local;
        for (auto& d : g.defines) {
          auto name = d.name;
          while (!used.insert(name).second)
            name = d.name + "_" + std::to_string(++serial);
          local.emplace(d.name, name);
          d.name = name;
        }
        bind(g.start, local, parent);
        for (auto& d : g.defines)
          bind(d.body, local, parent);
        append(definitions, g.defines);
      }
    };

    void
    desugar(ptr& p) {
      auto& v = p->data();
      if (auto m = std::get_if<mixed_pattern>(&v))
        v = interleave_pattern{std::move(m->content),
                               make_pattern(text_pattern{})};
      else if (auto o = std::get_if<optional_pattern>(&v))
        v = choice_pattern{std::move(o->content),
                           make_pattern(empty_pattern{})};
      else if (auto z = std::get_if<zero_or_more_pattern>(&v))
        v = choice_pattern{
            make_pattern(one_or_more_pattern{std::move(z->content)}),
            make_pattern(empty_pattern{})};
    }

    // 4.19. Check expansion cycles before eliminating notAllowed. Crossing
    // an element begins a new expansion, so recursive elements remain legal.
    struct graph {
      std::unordered_map<std::string, ptr*> defs;
      names reachable, active;
      std::vector<ptr*> pending;
      std::vector<ptr*> ordered;

      void
      visit(ptr& p) {
        if (p->holds<ref_pattern>()) {
          auto& name = p->get<ref_pattern>().name;
          if (active.contains(name))
            invalid("recursive reference without element: " + name,
                    p->location);
          if (reachable.insert(name).second) {
            active.insert(name);
            auto body = defs.at(name);
            visit(*body);
            ordered.push_back(body);
            active.erase(name);
          }
        } else if (p->holds<element_pattern>()) {
          if (auto& content = p->get<element_pattern>().content)
            pending.push_back(&content);
        } else
          children(*p, [&](ptr& child) { visit(child); });
      }

      void
      traverse(grammar_pattern& g) {
        reachable.clear();
        ordered.clear();
        visit(g.start);
        while (!pending.empty()) {
          auto next = pending.back();
          pending.pop_back();
          visit(*next);
        }
      }
    };

    bool
    forbidden(const ptr& p) {
      return p && p->holds<not_allowed_pattern>();
    }

    bool
    empty(const ptr& p) {
      return p && p->holds<empty_pattern>();
    }

    // Sections 4.20-4.21. Keep the surviving child's source position.
    void
    reduce(ptr& p, bool full,
           const std::unordered_map<std::string, ptr*>& defs) {
      desugar(p);
      children(*p, [&](ptr& child) { reduce(child, full, defs); });
      auto& v = p->data();
      ptr replacement;
      if (auto ref = std::get_if<ref_pattern>(&v);
          ref && defs.contains(ref->name)) {
        auto& body = *defs.at(ref->name);
        if (forbidden(body))
          v = not_allowed_pattern{};
        else if (full && empty(body))
          v = empty_pattern{};
      } else if (auto c = std::get_if<choice_pattern>(&v)) {
        if (forbidden(c->left))
          replacement = std::move(c->right);
        else if (forbidden(c->right) ||
                 (full && empty(c->left) && empty(c->right)))
          replacement = std::move(c->left);
      } else if (auto data = std::get_if<data_pattern>(&v)) {
        if (forbidden(data->except)) data->except.reset();
      } else if (!p->holds<element_pattern>()) {
        bool impossible = false;
        children(*p, [&](ptr& child) { impossible |= forbidden(child); });
        if (impossible)
          v = not_allowed_pattern{};
        else if (full) {
          auto strip = [&](auto& pair) {
            if (empty(pair.left))
              replacement = std::move(pair.right);
            else if (empty(pair.right))
              replacement = std::move(pair.left);
          };
          if (auto g = std::get_if<group_pattern>(&v)) strip(*g);
          if (auto i = std::get_if<interleave_pattern>(&v)) strip(*i);
          if (auto o = std::get_if<one_or_more_pattern>(&v);
              o && empty(o->content))
            v = empty_pattern{};
        }
      }
      if (replacement) p = std::move(replacement);
    }

    void
    simplify(grammar_pattern& g, bool full) {
      graph refs;
      for (auto& d : g.defines)
        refs.defs[d.name] = &d.body;
      // Erase only after reducing. Erasing moves the slots indexed by defs.
      refs.traverse(g);
      for (auto body : refs.ordered)
        reduce(*body, full, refs.defs);
      // A reference below an element can point to a definition visited
      // later. Propagate its reduced empty/notAllowed result as well.
      for (auto body : refs.ordered)
        reduce(*body, full, refs.defs);
      reduce(g.start, full, refs.defs);
      refs.traverse(g);
      std::erase_if(g.defines, [&](const define& d) {
        return !refs.reachable.contains(d.name);
      });
    }
  } // namespace

  rng::pattern
  rng_simplify_fragment(rng::pattern input) {
    auto p = rng::make_pattern(std::move(input));
    if (p->holds<rng::grammar_pattern>()) {
      auto& g = p->get<rng::grammar_pattern>();
      merge_combines(g.defines);
      if (g.start) simplify(g, false);
    } else
      reduce(p, false, {});
    return std::move(*p);
  }

  rng::pattern
  rng_simplify(rng::pattern input, const rng_file_resolver& resolver,
               const std::string& base_uri) {
    auto p = rng::make_pattern(std::move(input));
    auto base = base_uri.empty() ? p->location.uri : base_uri;
    resources files{resolver, {}};
    if (!base.empty()) files.active.insert(base);
    files.expand(p, base);
    if (!p->holds<rng::grammar_pattern>()) {
      auto loc = p->location;
      p = rng::make_pattern(rng::grammar_pattern{std::move(p), {}, {}});
      p->location = std::move(loc);
    }
    auto& g = p->get<rng::grammar_pattern>();
    flatten scopes;
    scopes.grammar(g, nullptr);
    g.defines = std::move(scopes.definitions);
    simplify(g, true);
    rng::check_restrictions(g);
    return std::move(*p);
  }
} // namespace xb
