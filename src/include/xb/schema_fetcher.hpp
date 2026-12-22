#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace xb {

  using transport_fn = std::function<std::string(const std::string& url)>;

  /// One HTTP hop. A redirect target must be an absolute URL.
  struct schema_response {
    std::string content;
    std::string redirect_url;
  };

  struct schema_transports {
    transport_fn local;
    std::function<schema_response(const std::string&)> network;
    long max_redirects = 5;
  };

#ifdef XB_HAS_CURL
  namespace service {
    struct http_options;
  }

  /// Pair the local reader with a single-hop HTTP(S) client.
  schema_transports
  make_schema_transports(transport_fn local,
                         const service::http_options& options);
#endif

  struct fetched_schema {
    std::string source_url;
    std::string content;
  };

  struct fetch_options {
    bool fail_fast = false;

    /// Permitted HTTP(S) schemes. URLs whose
    /// scheme is not in this set raise @c std::runtime_error before the
    /// transport is invoked.  Defaults to ={"https"}= so that an
    /// attacker-supplied @c schemaLocation cannot redirect the fetcher
    /// to @c file://, @c gopher://, etc.
    std::vector<std::string> scheme_allowlist = {"https"};

    /// When @c true, absolute local paths (URLs that begin with @c "/")
    /// are accepted for roots and imports of local documents alongside
    /// @ref scheme_allowlist.  Operators that intentionally pass a
    /// local schema to the CLI set this; libraries handling untrusted
    /// input should leave it @c false.
    bool allow_local_paths = false;
  };

  struct schema_location_entry {
    std::string url;
    std::string local_path;
    std::size_t size = 0;
  };

  struct fetch_manifest {
    std::string root_url;
    std::string fetched_at;
    std::vector<schema_location_entry> schemas;
  };

  std::string
  resolve_url(const std::string& base_url, const std::string& relative);

  /// Make a relative CLI path absolute, leaving URI schemes for authorization.
  std::string
  schema_source(const std::string& source);

  std::vector<fetched_schema>
  crawl_schemas(const std::string& root_url,
                const schema_transports& transports,
                const fetch_options& opts = {});

  /// Convenience overload for transports that never redirect.
  std::vector<fetched_schema>
  crawl_schemas(const std::string& root_url, const transport_fn& transport,
                const fetch_options& opts = {});

  std::vector<schema_location_entry>
  compute_local_paths(const std::vector<fetched_schema>& schemas);

  void
  write_manifest(const std::string& path, const fetch_manifest& manifest);

} // namespace xb
