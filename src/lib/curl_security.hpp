#pragma once

/// @file
/// Shared libcurl hardening helpers for schema GETs and service POSTs.

#include <xb/http_transport.hpp>
#include <xb/schema_fetcher.hpp>
#include <xb/wsdl_transport.hpp>

#include <arpa/inet.h>
#include <curl/curl.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

namespace xb::service::detail {

  /// Test whether an IPv4 address (host byte order) lies in any of the
  /// ranges xb refuses to connect to by default: this network (0/8), loopback
  /// (127/8), RFC 1918 private (10/8, 172.16/12, 192.168/16), link-local
  /// (169.254/16), CGNAT (100.64/10), broadcast (255.255.255.255), or
  /// the AWS / Azure / GCP cloud-metadata addresses.
  inline bool
  is_blocked_ipv4(std::uint32_t addr) {
    auto in_range = [&](std::uint32_t base, int prefix) {
      std::uint32_t mask =
          prefix == 0 ? 0 : (~std::uint32_t{0}) << (32 - prefix);
      return (addr & mask) == (base & mask);
    };
    if (in_range(0, 8)) return true;
    if (in_range(0x7F000000, 8)) return true;  // 127.0.0.0/8
    if (in_range(0x0A000000, 8)) return true;  // 10.0.0.0/8
    if (in_range(0xAC100000, 12)) return true; // 172.16.0.0/12
    if (in_range(0xC0A80000, 16)) return true; // 192.168.0.0/16
    if (in_range(0xA9FE0000, 16)) return true; // 169.254.0.0/16
    if (in_range(0x64400000, 10)) return true; // 100.64.0.0/10
    if (addr == 0xFFFFFFFFu) return true;      // 255.255.255.255
    if (addr == 0xA83F8110u) return true;      // 168.63.129.16 (Azure)
    return false;
  }

  /// Test whether an IPv6 address lies in any blocked range: loopback
  /// (::1/128), unspecified (::/128), link-local (fe80::/10),
  /// unique-local (fc00::/7), or IPv4-mapped where the embedded IPv4
  /// is itself blocked.
  inline bool
  is_blocked_ipv6(const std::uint8_t addr[16]) {
    static const std::uint8_t loopback[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                              0, 0, 0, 0, 0, 0, 0, 1};
    static const std::uint8_t unspec[16] = {0};
    if (std::memcmp(addr, loopback, 16) == 0) return true;
    if (std::memcmp(addr, unspec, 16) == 0) return true;
    if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0x80) return true; // fe80::/10
    if ((addr[0] & 0xFE) == 0xFC) return true;                    // fc00::/7
    // IPv4-mapped: ::ffff:a.b.c.d
    static const std::uint8_t v4mapped_prefix[12] = {0, 0, 0, 0, 0,    0,
                                                     0, 0, 0, 0, 0xFF, 0xFF};
    if (std::memcmp(addr, v4mapped_prefix, 12) == 0) {
      std::uint32_t v4 =
          (std::uint32_t(addr[12]) << 24) | (std::uint32_t(addr[13]) << 16) |
          (std::uint32_t(addr[14]) << 8) | std::uint32_t(addr[15]);
      return is_blocked_ipv4(v4);
    }
    return false;
  }

  // Check the resolved address before creating a socket, including on
  // redirects.
  inline curl_socket_t
  open_public_socket(void*, curlsocktype, curl_sockaddr* address) {
    if (address->family == AF_INET && address->addrlen >= sizeof(sockaddr_in)) {
      auto* ip = reinterpret_cast<const sockaddr_in*>(&address->addr);
      if (is_blocked_ipv4(ntohl(ip->sin_addr.s_addr))) return CURL_SOCKET_BAD;
    } else if (address->family == AF_INET6 &&
               address->addrlen >= sizeof(sockaddr_in6)) {
      auto* ip = reinterpret_cast<const sockaddr_in6*>(&address->addr);
      if (is_blocked_ipv6(ip->sin6_addr.s6_addr)) return CURL_SOCKET_BAD;
    } else {
      return CURL_SOCKET_BAD;
    }
    return ::socket(address->family, address->socktype, address->protocol);
  }

  /// Sink used as @c CURLOPT_WRITEDATA. @ref write_callback returns
  /// short of the requested length once @ref max_bytes would be
  /// exceeded, causing libcurl to abort the transfer.
  struct write_sink {
    std::string body;
    std::size_t max_bytes = 0;
  };

  inline size_t
  write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* sink = static_cast<write_sink*>(userdata);
    if (size && sink->body.size() <= sink->max_bytes &&
        nmemb <= (sink->max_bytes - sink->body.size()) / size) {
      try {
        sink->body.append(ptr, size * nmemb);
        return size * nmemb;
      } catch (...) {
        // Never unwind through libcurl.
        return 0;
      }
    }
    return 0;
  }

  inline bool
  file_is_readable(const std::string& path) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode) && ::access(path.c_str(), R_OK) == 0;
  }

  class curl_backend {
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{
        curl_easy_init(), curl_easy_cleanup};
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers{
        nullptr, curl_slist_free_all};

    static void
    check(CURLcode result) {
      if (result != CURLE_OK)
        throw transport_error(std::string("HTTP request failed: ") +
                              curl_easy_strerror(result));
    }

  public:
    curl_backend() {
      if (!handle) throw transport_error("failed to initialize libcurl");
    }

    void
    reset() {
      curl_easy_reset(handle.get());
      headers.reset();
    }

    template <class T>
    void
    set(CURLoption option, T value) {
      check(curl_easy_setopt(handle.get(), option, value));
    }

    void
    header(const std::string& line) {
      if (auto* list = curl_slist_append(headers.get(), line.c_str())) {
        headers.release();
        headers.reset(list);
      } else {
        throw transport_error("failed to allocate HTTP header");
      }
    }

    void
    perform() {
      if (headers) set(CURLOPT_HTTPHEADER, headers.get());
      check(curl_easy_perform(handle.get()));
    }

    long
    status() {
      long code = 0;
      check(curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &code));
      return code;
    }

    std::string
    info(CURLINFO field) {
      char* text = nullptr;
      check(curl_easy_getinfo(handle.get(), field, &text));
      return text ? text : "";
    }
  };

  template <class Backend>
  std::string
  transfer(Backend& backend, const std::string& url, const http_options& opts,
           bool follow) {
    write_sink sink{{}, opts.max_response_bytes};
    backend.set(CURLOPT_URL, url.c_str());
    backend.set(CURLOPT_CONNECTTIMEOUT_MS,
                static_cast<long>(opts.connect_timeout.count()));
    backend.set(CURLOPT_TIMEOUT_MS,
                static_cast<long>(opts.request_timeout.count()));
    backend.set(CURLOPT_PROTOCOLS_STR, "http,https");
    backend.set(CURLOPT_FOLLOWLOCATION, follow ? 1L : 0L);
    backend.set(CURLOPT_MAXREDIRS, opts.max_redirects);
    backend.set(CURLOPT_REDIR_PROTOCOLS_STR, "https");
    backend.set(CURLOPT_SSL_VERIFYPEER, opts.verify_peer ? 1L : 0L);
    backend.set(CURLOPT_SSL_VERIFYHOST, opts.verify_peer ? 2L : 0L);
    if (!opts.ca_bundle.empty()) {
      if (file_is_readable(opts.ca_bundle))
        backend.set(CURLOPT_CAINFO, opts.ca_bundle.c_str());
      else
        throw transport_error("ca_bundle is not a readable file: " +
                              opts.ca_bundle);
    }
    if (!opts.client_cert.empty())
      backend.set(CURLOPT_SSLCERT, opts.client_cert.c_str());
    if (!opts.client_key.empty())
      backend.set(CURLOPT_SSLKEY, opts.client_key.c_str());
    if (opts.block_private_destinations) {
      // A proxy would hide the destination address from the socket check.
      backend.set(CURLOPT_PROXY, "");
      backend.set(CURLOPT_OPENSOCKETFUNCTION, open_public_socket);
    }
    backend.set(CURLOPT_MAXFILESIZE_LARGE,
                static_cast<curl_off_t>(opts.max_response_bytes));
    backend.set(CURLOPT_WRITEFUNCTION, write_callback);
    backend.set(CURLOPT_WRITEDATA, &sink);
    backend.perform();
    return std::move(sink.body);
  }

  template <class Backend>
  schema_response
  schema_get(Backend& backend, const std::string& url,
             const http_options& opts) {
    backend.set(CURLOPT_HTTPGET, 1L);
    backend.set(CURLOPT_FAILONERROR, 1L);
    // The crawler authorizes each hop against its scheme allowlist.
    auto body = transfer(backend, url, opts, false);
    auto status = backend.status();
    if (status >= 300 && status < 400) {
      auto next = backend.info(CURLINFO_REDIRECT_URL);
      if (opts.follow_redirects && !next.empty()) return {{}, std::move(next)};
      throw transport_error("schema redirect unavailable or disabled");
    }
    return {std::move(body), {}};
  }

  template <class Body>
  struct post_request {
    std::string content_type;
    std::string action;
    Body body;
  };

  post_request<std::string>
  soap_post(const soap::envelope&, const std::string&);
  post_request<std::vector<std::byte>>
  mtom_post(const soap::envelope&, const std::string&, std::size_t);

  template <class Backend, class Body>
  http_response
  send_post(Backend& backend, const std::string& url, const http_options& opts,
            const post_request<Body>& post) {
    backend.reset();
    backend.set(CURLOPT_POST, 1L);
    backend.set(CURLOPT_POSTFIELDSIZE_LARGE,
                static_cast<curl_off_t>(post.body.size()));
    backend.set(CURLOPT_POSTFIELDS,
                reinterpret_cast<const char*>(post.body.data()));
    backend.header("Content-Type: " + post.content_type);
    if (!post.action.empty())
      backend.header("SOAPAction: \"" + post.action + "\"");
    auto body = transfer(backend, url, opts, opts.follow_redirects);
    return {static_cast<int>(backend.status()),
            backend.info(CURLINFO_CONTENT_TYPE), std::move(body)};
  }
} // namespace xb::service::detail
