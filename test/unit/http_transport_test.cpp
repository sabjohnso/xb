#include <xb/http_transport.hpp>

#include <catch2/catch_test_macros.hpp>

namespace svc = xb::service;

// -- http_options -------------------------------------------------------------

TEST_CASE("http_options: default values", "[http_transport]") {
  svc::http_options opts;
  CHECK(opts.connect_timeout == std::chrono::milliseconds{30000});
  CHECK(opts.request_timeout == std::chrono::milliseconds{60000});
  CHECK(opts.follow_redirects == true);
  CHECK(opts.verify_peer == true);
  CHECK(opts.ca_bundle.empty());
  CHECK(opts.client_cert.empty());
  CHECK(opts.client_key.empty());
  // Hardening defaults
  CHECK(opts.max_redirects == 5);
  CHECK(opts.max_response_bytes == 64ULL * 1024ULL * 1024ULL);
}

TEST_CASE("http_options: equality", "[http_transport]") {
  svc::http_options a;
  svc::http_options b;
  CHECK(a == b);

  b.connect_timeout = std::chrono::milliseconds{5000};
  CHECK_FALSE(a == b);
}

TEST_CASE("http_options: custom values", "[http_transport]") {
  svc::http_options opts;
  opts.connect_timeout = std::chrono::milliseconds{10000};
  opts.request_timeout = std::chrono::milliseconds{30000};
  opts.follow_redirects = false;
  opts.verify_peer = false;
  opts.ca_bundle = "/etc/ssl/certs/ca-certificates.crt";
  opts.client_cert = "/path/to/cert.pem";
  opts.client_key = "/path/to/key.pem";

  CHECK(opts.connect_timeout == std::chrono::milliseconds{10000});
  CHECK(opts.follow_redirects == false);
  CHECK(opts.ca_bundle == "/etc/ssl/certs/ca-certificates.crt");
}

// -- http_response ------------------------------------------------------------

TEST_CASE("http_response: default values", "[http_transport]") {
  svc::http_response resp;
  CHECK(resp.status_code == 0);
  CHECK(resp.content_type.empty());
  CHECK(resp.body.empty());
}

TEST_CASE("http_response: equality", "[http_transport]") {
  svc::http_response a;
  a.status_code = 200;
  a.content_type = "text/xml";
  a.body = "<response/>";

  svc::http_response b = a;
  CHECK(a == b);

  b.status_code = 500;
  CHECK_FALSE(a == b);
}

// -- http_options move semantics
// -----------------------------------------------

TEST_CASE("http_options: move construction", "[http_transport]") {
  svc::http_options a;
  a.ca_bundle = "/path/to/ca.pem";
  a.connect_timeout = std::chrono::milliseconds{5000};

  svc::http_options b = std::move(a);
  CHECK(b.ca_bundle == "/path/to/ca.pem");
  CHECK(b.connect_timeout == std::chrono::milliseconds{5000});
}

TEST_CASE("http_response: move construction", "[http_transport]") {
  svc::http_response a;
  a.status_code = 200;
  a.body = "<response/>";

  svc::http_response b = std::move(a);
  CHECK(b.status_code == 200);
  CHECK(b.body == "<response/>");
}

// -- http_transport (pimpl basics, requires curl) -----------------------------

#ifdef XB_HAS_CURL
TEST_CASE("http_transport: constructor succeeds with default options",
          "[http_transport]") {
  CHECK_NOTHROW(svc::http_transport{});
}

TEST_CASE("http_transport: constructor succeeds with custom options",
          "[http_transport]") {
  svc::http_options opts;
  opts.connect_timeout = std::chrono::milliseconds{5000};
  CHECK_NOTHROW(svc::http_transport{opts});
}

TEST_CASE("http_transport: move construction", "[http_transport]") {
  svc::http_transport a;
  svc::http_transport b = std::move(a);
  (void)b;
}

TEST_CASE("http_transport: unreachable endpoint throws transport_error",
          "[http_transport]") {
  svc::http_options opts;
  opts.connect_timeout = std::chrono::milliseconds{500};
  opts.request_timeout = std::chrono::milliseconds{1000};
  svc::http_transport t(opts);
  xb::soap::envelope env;
  env.version = xb::soap::soap_version::v1_1;

  CHECK_THROWS_AS(t.call("http://192.0.2.1:1/nonexistent", "urn:test", env),
                  svc::transport_error);
}

#ifdef XB_HAS_POSIX_SOCKETS

#include <xb/http_listener.hpp>

#include <chrono>
#include <thread>

TEST_CASE("http_transport: refuses to connect to loopback by default",
          "[http_transport][security][SSRF]") {
  // Stand up a real listener on 127.0.0.1 so the destination accepts
  // connections; the transport must still refuse via the prereq
  // callback before any HTTP I/O happens.
  svc::http_listener listener({.bind_address = "127.0.0.1", .port = 0});
  auto port = listener.listening_port();

  std::thread t([&] {
    listener.serve(
        [](const std::string&, const xb::soap::envelope& req) { return req; });
  });

  svc::http_options opts;
  opts.connect_timeout = std::chrono::milliseconds{500};
  opts.request_timeout = std::chrono::milliseconds{500};
  svc::http_transport client(opts);

  xb::soap::envelope env;
  env.version = xb::soap::soap_version::v1_1;
  auto endpoint = "http://127.0.0.1:" + std::to_string(port) + "/";

  bool threw = false;
  try {
    client.call(endpoint, "urn:test", env);
  } catch (const svc::transport_error&) { threw = true; }

  listener.stop();
  t.join();
  CHECK(threw);
}

TEST_CASE("http_transport: opt-in permits loopback connection",
          "[http_transport][security][SSRF]") {
  svc::http_listener listener({.bind_address = "127.0.0.1", .port = 0});
  auto port = listener.listening_port();

  std::thread t([&] {
    listener.serve([](const std::string&, const xb::soap::envelope& req) {
      xb::soap::envelope resp;
      resp.version = req.version;
      return resp;
    });
  });

  svc::http_options opts;
  opts.block_private_destinations = false;
  opts.connect_timeout = std::chrono::milliseconds{1000};
  opts.request_timeout = std::chrono::milliseconds{1000};
  svc::http_transport client(opts);

  xb::soap::envelope env;
  env.version = xb::soap::soap_version::v1_1;
  auto endpoint = "http://127.0.0.1:" + std::to_string(port) + "/";

  CHECK_NOTHROW(client.call(endpoint, "urn:test", env));

  listener.stop();
  t.join();
}

#endif // XB_HAS_POSIX_SOCKETS

TEST_CASE("http_transport: missing CA bundle file is rejected",
          "[http_transport][security][TLS]") {
  // Configuring a non-existent CA bundle would, with some libcurl
  // builds, silently fall back to the system store. The hardening must
  // refuse the request explicitly so that a typo does not turn into a
  // security-relevant fallback.
  svc::http_options opts;
  opts.connect_timeout = std::chrono::milliseconds{500};
  opts.request_timeout = std::chrono::milliseconds{1000};
  opts.ca_bundle = "/tmp/xb-no-such-ca-bundle-9d4e3f.pem";
  svc::http_transport t(opts);
  xb::soap::envelope env;
  env.version = xb::soap::soap_version::v1_1;

  CHECK_THROWS_AS(t.call("https://example.com/x", "urn:test", env),
                  svc::transport_error);
}
#endif

#ifdef XB_HAS_CURL
#include "../../src/lib/curl_security.hpp"
#include <catch2/matchers/catch_matchers.hpp>
#include <limits>
#include <map>
#include <type_traits>

namespace {
  namespace detail = xb::service::detail;

  struct recording_backend {
    std::map<CURLoption, long long> numbers;
    std::map<CURLoption, std::string> strings;
    std::vector<std::string> headers;
    detail::write_sink* sink = nullptr;
    curl_write_callback write = nullptr;
    curl_opensocket_callback open_socket = nullptr;
    std::string data;

    template <class T>
    void
    set(CURLoption option, T value) {
      if constexpr (std::is_integral_v<T>)
        numbers[option] = value;
      else if constexpr (std::is_same_v<T, const char*>) {
        if (option == CURLOPT_POSTFIELDS)
          strings[option].assign(value,
                                 numbers.at(CURLOPT_POSTFIELDSIZE_LARGE));
        else
          strings[option] = value;
      } else if constexpr (std::is_same_v<T, detail::write_sink*>)
        sink = value;
      else if constexpr (std::is_convertible_v<T, curl_write_callback>)
        write = value;
      else if constexpr (std::is_convertible_v<T, curl_opensocket_callback>)
        open_socket = value;
    }

    void
    reset() {
      *this = recording_backend{};
    }

    void
    header(const std::string& h) {
      headers.push_back(h);
    }

    void
    perform() {
      REQUIRE(sink);
      REQUIRE(write);
      CHECK(sink->max_bytes == 512);
      CHECK(numbers.at(CURLOPT_MAXFILESIZE_LARGE) == 512);
      CHECK(numbers.at(CURLOPT_MAXREDIRS) == 3);
      CHECK(numbers.at(CURLOPT_SSL_VERIFYPEER) == 1);
      CHECK(numbers.at(CURLOPT_SSL_VERIFYHOST) == 2);
      CHECK(strings.at(CURLOPT_PROTOCOLS_STR) == "http,https");
      CHECK(strings.at(CURLOPT_REDIR_PROTOCOLS_STR) == "https");
      CHECK(strings.at(CURLOPT_PROXY).empty());
      REQUIRE(open_socket != nullptr);
      curl_sockaddr blocked{};
      blocked.family = AF_INET;
      blocked.addrlen = sizeof(sockaddr_in);
      blocked.socktype = SOCK_STREAM;
      sockaddr_in ip{};
      ip.sin_family = AF_INET;
      ip.sin_addr.s_addr = htonl(0xa83f8110);
      std::memcpy(&blocked.addr, &ip, sizeof(ip));
      CHECK(open_socket(nullptr, CURLSOCKTYPE_IPCXN, &blocked) ==
            CURL_SOCKET_BAD);
      CHECK(write(data.data(), 1, data.size(), sink) == data.size());
    }

    std::string redirect;

    long
    status() {
      return redirect.empty() ? 200 : 302;
    }

    std::string
    info(CURLINFO field) {
      if (!redirect.empty()) CHECK(field == CURLINFO_REDIRECT_URL);
      return redirect;
    }
  };
} // namespace

TEST_CASE("bounded writes stop at the first excess byte", "[http_transport]") {
  std::string chunk(64, 'x');
  for (size_t limit = 0; limit <= chunk.size(); ++limit) {
    for (size_t split = 0; split <= limit; ++split) {
      detail::write_sink sink{{}, limit};
      REQUIRE(detail::write_callback(chunk.data(), 1, split, &sink) == split);
      REQUIRE(detail::write_callback(chunk.data(), 1, limit - split, &sink) ==
              limit - split);
      REQUIRE(detail::write_callback(chunk.data(), 1, 1, &sink) == 0);
      REQUIRE(sink.body == chunk.substr(0, limit));
    }
  }
  detail::write_sink sink{{}, 64};
  CHECK(detail::write_callback(chunk.data(), 2,
                               std::numeric_limits<size_t>::max() / 2 + 2,
                               &sink) == 0);
  CHECK(sink.body.empty());
}

TEST_CASE("destination policy checks synthetic socket addresses",
          "[http_transport]") {
  for (unsigned i = 0; i < 256; ++i) {
    CHECK(detail::is_blocked_ipv4(i << 16 | 0xffff));
  }
  CHECK(detail::is_blocked_ipv4(0xa83f8110));
  CHECK_FALSE(detail::is_blocked_ipv4(0xa8fe7e10));
  CHECK_FALSE(detail::is_blocked_ipv4(0x01000000));
  in6_addr addr{};
  for (auto ip : {"::ffff:0.1.2.3", "::ffff:168.63.129.16", "::1", "fe80::1",
                  "fc00::1"}) {
    REQUIRE(inet_pton(AF_INET6, ip, &addr) == 1);
    CHECK(detail::is_blocked_ipv6(addr.s6_addr));
  }
}

TEST_CASE("the CLI schema adapter forwards the configured HTTP policy",
          "[http_transport]") {
  svc::http_options opts;
  opts.max_redirects = 2;
  opts.ca_bundle = "/tmp/xb-no-such-ca-bundle-9d4e3f.pem";
  auto io = xb::make_schema_transports({}, opts);
  CHECK(io.max_redirects == 2);
  CHECK_THROWS_WITH(io.network("https://host.invalid/"),
                    "ca_bundle is not a readable file: " + opts.ca_bundle);
}

TEST_CASE("GET and both POST adapters configure policy before every transfer",
          "[http_transport]") {
  svc::http_options opts;
  opts.max_response_bytes = 512;
  opts.max_redirects = 3;
  int calls = 0;
  xb::schema_transports io;
  io.network = [&](const std::string& url) {
    recording_backend backend;
    ++calls;
    if (calls == 1) backend.redirect = "https://cdn/sub/main";
    if (calls == 2)
      backend.data =
          R"(<xs:schema xmlns:xs="http://www.w3.org/2001/XMLSchema"><xs:include schemaLocation="b"/></xs:schema>)";
    auto response = detail::schema_get(backend, url, opts);
    CHECK(backend.strings.at(CURLOPT_URL) == url);
    if (calls == 3) CHECK(url == "https://cdn/sub/b");
    CHECK(backend.numbers.at(CURLOPT_HTTPGET) == 1);
    CHECK(backend.numbers.at(CURLOPT_FOLLOWLOCATION) == 0);
    CHECK(backend.numbers.at(CURLOPT_FAILONERROR) == 1);
    CHECK(backend.headers.empty());
    CHECK_FALSE(backend.strings.contains(CURLOPT_POSTFIELDS));
    return response;
  };
  REQUIRE(xb::crawl_schemas("https://host/a", io).size() == 2);
  CHECK(calls == 3);
  xb::soap::envelope env;
  for (auto v : {xb::soap::soap_version::v1_1, xb::soap::soap_version::v1_2}) {
    env.version = v;
    recording_backend backend;
    auto post = detail::soap_post(env, "action");
    detail::send_post(backend, "https://host", opts, post);
    CHECK(backend.numbers.at(CURLOPT_POST) == 1);
    CHECK(backend.numbers.at(CURLOPT_FOLLOWLOCATION) == 1);
    CHECK(backend.strings.at(CURLOPT_POSTFIELDS).find("Envelope") !=
          std::string::npos);
    if (v == xb::soap::soap_version::v1_1)
      CHECK(backend.headers ==
            std::vector<std::string>{"Content-Type: text/xml; charset=utf-8",
                                     "SOAPAction: \"action\""});
    else
      CHECK(backend.headers ==
            std::vector<std::string>{"Content-Type: application/soap+xml; "
                                     "charset=utf-8; action=\"action\""});
  }
  recording_backend backend;
  auto post = detail::mtom_post(env, "action", 1024);
  detail::send_post(backend, "https://host", opts, post);
  CHECK(backend.numbers.at(CURLOPT_POST) == 1);
  REQUIRE(backend.headers.size() == 2);
  CHECK(backend.headers.front().starts_with("Content-Type: multipart/related"));
  CHECK(backend.headers.back() == "SOAPAction: \"action\"");
  CHECK(backend.strings.at(CURLOPT_POSTFIELDS).find("application/xop+xml") !=
        std::string::npos);
  CHECK(backend.numbers.at(CURLOPT_POSTFIELDSIZE_LARGE) ==
        static_cast<long long>(post.body.size()));
  CHECK(backend.strings.at(CURLOPT_POSTFIELDS) ==
        std::string(reinterpret_cast<const char*>(post.body.data()),
                    post.body.size()));
}
#endif
