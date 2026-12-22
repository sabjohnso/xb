#include <xb/schema_fetcher.hpp>

#include <xb/expat_reader.hpp>
#include <xb/rng_compact_parser.hpp>
#include <xb/rng_parser.hpp>
#include <xb/schema_parser.hpp>

#include <algorithm>
#include <cctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <variant>
#include <vector>

namespace xb {

  namespace {

    bool
    has_extension(const std::string& url, const std::string& ext) {
      if (url.size() < ext.size()) return false;
      auto suffix = url.substr(url.size() - ext.size());
      for (std::size_t i = 0; i < ext.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(suffix[i])) !=
            std::tolower(static_cast<unsigned char>(ext[i])))
          return false;
      }
      return true;
    }

    // Collect external references from a RELAX NG pattern tree
    void
    collect_rng_refs(const rng::pattern& p, std::vector<std::string>& refs) {
      if (p.holds<rng::external_ref_pattern>()) {
        auto& href = p.get<rng::external_ref_pattern>().href;
        if (!href.empty()) refs.push_back(href);
      } else if (p.holds<rng::grammar_pattern>()) {
        auto& g = p.get<rng::grammar_pattern>();
        if (g.start) collect_rng_refs(*g.start, refs);
        for (auto& d : g.defines) {
          if (d.body) collect_rng_refs(*d.body, refs);
        }
        for (auto& inc : g.includes) {
          if (!inc.href.empty()) refs.push_back(inc.href);
        }
      } else if (p.holds<rng::element_pattern>()) {
        auto& e = p.get<rng::element_pattern>();
        if (e.content) collect_rng_refs(*e.content, refs);
      } else if (p.holds<rng::attribute_pattern>()) {
        auto& a = p.get<rng::attribute_pattern>();
        if (a.content) collect_rng_refs(*a.content, refs);
      } else if (p.holds<rng::group_pattern>()) {
        auto& g = p.get<rng::group_pattern>();
        if (g.left) collect_rng_refs(*g.left, refs);
        if (g.right) collect_rng_refs(*g.right, refs);
      } else if (p.holds<rng::interleave_pattern>()) {
        auto& il = p.get<rng::interleave_pattern>();
        if (il.left) collect_rng_refs(*il.left, refs);
        if (il.right) collect_rng_refs(*il.right, refs);
      } else if (p.holds<rng::choice_pattern>()) {
        auto& ch = p.get<rng::choice_pattern>();
        if (ch.left) collect_rng_refs(*ch.left, refs);
        if (ch.right) collect_rng_refs(*ch.right, refs);
      } else if (p.holds<rng::one_or_more_pattern>()) {
        auto& om = p.get<rng::one_or_more_pattern>();
        if (om.content) collect_rng_refs(*om.content, refs);
      } else if (p.holds<rng::zero_or_more_pattern>()) {
        auto& zm = p.get<rng::zero_or_more_pattern>();
        if (zm.content) collect_rng_refs(*zm.content, refs);
      } else if (p.holds<rng::optional_pattern>()) {
        auto& op = p.get<rng::optional_pattern>();
        if (op.content) collect_rng_refs(*op.content, refs);
      } else if (p.holds<rng::mixed_pattern>()) {
        auto& mp = p.get<rng::mixed_pattern>();
        if (mp.content) collect_rng_refs(*mp.content, refs);
      } else if (p.holds<rng::list_pattern>()) {
        auto& lp = p.get<rng::list_pattern>();
        if (lp.content) collect_rng_refs(*lp.content, refs);
      }
    }

    /// Extract the URI scheme from @p url (everything before the first
    /// ":"), or the empty string if @p url has no scheme.  The scheme
    /// must be a valid RFC 3986 scheme (alpha[alpha|digit|+|-|.]*).
    std::string
    extract_scheme(const std::string& url) {
      auto colon = url.find(':');
      if (colon == std::string::npos || colon == 0) return "";
      auto slash = url.find('/');
      if (slash != std::string::npos && slash < colon) return "";
      auto first = static_cast<unsigned char>(url[0]);
      if (!std::isalpha(first)) return "";
      for (std::size_t i = 1; i < colon; ++i) {
        auto c = static_cast<unsigned char>(url[i]);
        if (!std::isalnum(c) && c != '+' && c != '-' && c != '.') return "";
      }
      std::string s = url.substr(0, colon);
      std::transform(s.begin(), s.end(), s.begin(),
                     [](unsigned char c) { return std::tolower(c); });
      return s;
    }

    struct local_path {
      std::string path;
    };

    struct network_url {
      std::string scheme;
      std::string authority;
      std::string path;
      std::string query;

      std::string
      str() const {
        return scheme + "://" + authority + path + query;
      }
    };

    using resource = std::variant<local_path, network_url>;

    network_url
    parse_network(const std::string& url) {
      auto scheme = extract_scheme(url);
      auto start = scheme.size() + 3;
      auto end = url.find_first_of("/?#", start);
      if ((scheme == "https" || scheme == "http") &&
          url.substr(scheme.size(), 3) == "://" && start < url.size() &&
          start != end && url.find_first_of(" \\\t\r\n") == std::string::npos &&
          url.find('\0') == std::string::npos) {
        auto suffix =
            end == std::string::npos ? std::string{} : url.substr(end);
        suffix = suffix.substr(0, suffix.find('#'));
        auto q = suffix.find('?');
        return {scheme, url.substr(start, end - start), suffix.substr(0, q),
                q == std::string::npos ? "" : suffix.substr(q)};
      } else {
        throw std::runtime_error("refusing invalid or unsupported URL: " + url);
      }
    }

    resource
    classify(const std::string& url) {
      if (extract_scheme(url).empty()) return local_path{url};
      return parse_network(url);
    }

    std::string
    authorize(const resource& target, const fetch_options& opts) {
      if (auto* local = std::get_if<local_path>(&target)) {
        if (opts.allow_local_paths && local->path.starts_with('/'))
          return local->path;
      } else {
        const auto& net = std::get<network_url>(target);
        const auto& allow = opts.scheme_allowlist;
        if (std::find(allow.begin(), allow.end(), net.scheme) != allow.end())
          return net.str();
      }
      throw std::runtime_error("resource denied by fetch policy");
    }

    // Return the parent directory of a path (everything up to last '/').
    std::string
    parent_path(const std::string& path) {
      auto pos = path.rfind('/');
      if (pos == std::string::npos) return "";
      return path.substr(0, pos + 1);
    }

    // Normalize a path: resolve "." and ".." components.
    std::string
    normalize_path(const std::string& path) {
      std::vector<std::string> parts;
      std::string component;
      for (std::size_t i = 0; i < path.size(); ++i) {
        if (path[i] == '/') {
          if (component == "..") {
            if (!parts.empty()) parts.pop_back();
          } else if (component != "." && !component.empty()) {
            parts.push_back(component);
          }
          component.clear();
        } else {
          component += path[i];
        }
      }
      if (component == "..") {
        if (!parts.empty()) parts.pop_back();
      } else if (component != "." && !component.empty()) {
        parts.push_back(component);
      }

      std::string result;
      if (!path.empty() && path[0] == '/') result = "/";
      for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) result += "/";
        result += parts[i];
      }
      return result;
    }

    resource
    resolve(const resource& base, const std::string& ref) {
      if (!extract_scheme(ref).empty()) return parse_network(ref);
      if (auto* local = std::get_if<local_path>(&base)) {
        return local_path{normalize_path(
            ref.starts_with('/') ? ref : parent_path(local->path) + ref)};
      }
      auto net = std::get<network_url>(base);
      if (ref.starts_with("//")) return parse_network(net.scheme + ":" + ref);
      auto suffix = ref.substr(0, ref.find('#'));
      auto q = suffix.find('?');
      auto path = suffix.substr(0, q);
      if (!suffix.empty())
        net.query = q == std::string::npos ? "" : suffix.substr(q);
      if (!path.empty()) {
        auto parent = net.path.empty() ? "/" : parent_path(net.path);
        net.path = normalize_path(path.starts_with('/') ? path : parent + path);
        if (path.ends_with('/') && !net.path.ends_with('/')) net.path += '/';
      }
      return parse_network(net.str());
    }

    std::vector<std::string>
    references(const std::string& path, const std::string& content) {
      std::vector<std::string> refs;
      if (has_extension(path, ".rnc")) {
        rng_compact_parser parser;
        collect_rng_refs(parser.parse(content), refs);
      } else {
        expat_reader reader(content);
        if (has_extension(path, ".rng")) {
          rng_xml_parser parser;
          collect_rng_refs(parser.parse(reader), refs);
        } else {
          schema_parser parser;
          auto schema = parser.parse(reader);
          for (const auto& imp : schema.imports())
            if (!imp.schema_location.empty())
              refs.push_back(imp.schema_location);
          for (const auto& inc : schema.includes())
            if (!inc.schema_location.empty())
              refs.push_back(inc.schema_location);
        }
      }
      return refs;
    }

    std::string
    extract_path(const std::string& url) {
      if (extract_scheme(url).empty()) return url;
      return parse_network(url).path;
    }

    struct pending {
      resource target;
      long redirects = 0;
    };
  } // namespace

  std::string
  schema_source(const std::string& source) {
    return extract_scheme(source).empty()
               ? std::filesystem::absolute(source).string()
               : source;
  }

  std::string
  resolve_url(const std::string& base_url, const std::string& relative) {
    auto target = resolve(classify(base_url), relative);
    if (auto* local = std::get_if<local_path>(&target)) return local->path;
    return std::get<network_url>(target).str();
  }

  std::vector<fetched_schema>
  crawl_schemas(const std::string& root_url, const transport_fn& transport,
                const fetch_options& opts) {
    return crawl_schemas(root_url,
                         schema_transports{transport,
                                           [&](const std::string& url) {
                                             return schema_response{
                                                 transport(url), {}};
                                           }},
                         opts);
  }

  std::vector<fetched_schema>
  crawl_schemas(const std::string& root_url, const schema_transports& io,
                const fetch_options& opts) {
    std::vector<fetched_schema> results;
    std::deque<pending> queue{{classify(root_url)}};
    std::unordered_set<std::string> visited;

    while (!queue.empty()) {
      auto [target, redirects] = std::move(queue.front());
      queue.pop_front();
      auto url = authorize(target, opts);
      if (!visited.insert(url).second) continue;

      schema_response response;
      try {
        if (std::holds_alternative<local_path>(target))
          response.content = io.local(url);
        else
          response = io.network(url);
      } catch (const std::exception& e) {
        if (opts.fail_fast) throw;
        std::cerr << "xb fetch: warning: " << e.what() << "\n";
        continue;
      }

      if (!response.redirect_url.empty()) {
        auto next = parse_network(response.redirect_url);
        if (next.scheme != "https" || redirects >= io.max_redirects)
          throw std::runtime_error("redirect denied by fetch policy");
        queue.push_front({std::move(next), redirects + 1});
        continue;
      }

      results.push_back({url, std::move(response.content)});
      std::vector<std::string> refs;
      try {
        const auto* network = std::get_if<network_url>(&target);
        refs =
            references(network ? network->path : url, results.back().content);
      } catch (const std::exception&) {
        // Keep unparseable content. Authorization errors must never be
        // swallowed.
        continue;
      }
      for (const auto& ref : refs)
        queue.push_back({resolve(target, ref)});
    }
    return results;
  }

  namespace {

    // Find the longest common directory prefix across paths (at '/'
    // boundaries).
    std::string
    common_dir_prefix(const std::vector<std::string>& paths) {
      if (paths.empty()) return "";
      if (paths.size() == 1) {
        auto pos = paths[0].rfind('/');
        if (pos == std::string::npos) return "";
        return paths[0].substr(0, pos + 1);
      }

      auto first = paths[0];
      std::size_t prefix_len = first.size();

      for (std::size_t i = 1; i < paths.size(); ++i) {
        std::size_t j = 0;
        auto limit = std::min(prefix_len, paths[i].size());
        while (j < limit && first[j] == paths[i][j])
          ++j;
        prefix_len = j;
      }

      // Truncate to last '/' boundary
      auto prefix = first.substr(0, prefix_len);
      auto pos = prefix.rfind('/');
      if (pos == std::string::npos) return "";
      return prefix.substr(0, pos + 1);
    }

  } // namespace

  std::vector<schema_location_entry>
  compute_local_paths(const std::vector<fetched_schema>& schemas) {
    std::vector<std::string> paths;
    paths.reserve(schemas.size());
    for (const auto& s : schemas) {
      // Never let a URL's dot segments or doubled slashes turn the output
      // name into a parent traversal or an absolute filesystem path.
      auto path = normalize_path(extract_path(s.source_url));
      if (path.empty() || path == "/") path = "/index.xsd";
      paths.push_back(std::move(path));
    }

    auto prefix = common_dir_prefix(paths);
    auto prefix_len = prefix.size();

    std::vector<schema_location_entry> entries;
    entries.reserve(schemas.size());
    for (std::size_t i = 0; i < schemas.size(); ++i) {
      schema_location_entry entry;
      entry.url = schemas[i].source_url;
      entry.local_path = paths[i].substr(prefix_len);
      entry.size = schemas[i].content.size();
      entries.push_back(std::move(entry));
    }
    return entries;
  }

  namespace {

    std::string
    json_escape(const std::string& s) {
      std::string out;
      out.reserve(s.size());
      for (char c : s) {
        switch (c) {
          case '"':
            out += "\\\"";
            break;
          case '\\':
            out += "\\\\";
            break;
          case '\n':
            out += "\\n";
            break;
          case '\r':
            out += "\\r";
            break;
          case '\t':
            out += "\\t";
            break;
          default:
            out += c;
            break;
        }
      }
      return out;
    }

  } // namespace

  void
  write_manifest(const std::string& path, const fetch_manifest& manifest) {
    std::ofstream out(path);
    if (!out) throw std::runtime_error("cannot write manifest: " + path);

    out << "{\n";
    out << "  \"root\": \"" << json_escape(manifest.root_url) << "\",\n";
    out << "  \"fetched\": \"" << json_escape(manifest.fetched_at) << "\",\n";
    out << "  \"schemas\": [\n";

    for (std::size_t i = 0; i < manifest.schemas.size(); ++i) {
      const auto& s = manifest.schemas[i];
      out << "    {\"url\": \"" << json_escape(s.url) << "\", "
          << "\"path\": \"" << json_escape(s.local_path) << "\", "
          << "\"size\": " << s.size << "}";
      if (i + 1 < manifest.schemas.size()) out << ",";
      out << "\n";
    }

    out << "  ]\n";
    out << "}\n";
  }

} // namespace xb
