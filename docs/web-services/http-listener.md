# HTTP Listener

The `http_listener` class is a built-in HTTP server for hosting SOAP services.
It implements the `soap_listener` interface using POSIX sockets and lives in
the `xb::service` namespace.

!!! note "Requires POSIX sockets"
    `http_listener` is available on Linux and macOS (`XB_HAS_POSIX_SOCKETS`
    is defined). Windows users can implement the `soap_listener` interface
    with their own HTTP server.

## Basic Usage

```cpp
#include <xb/http_listener.hpp>

xb::service::http_listener server({.port = 8080});

// serve() blocks until stop() is called
server.serve([](const std::string& soap_action,
                const xb::soap::envelope& request)
                 -> xb::soap::envelope {
    // Handle the request and return a response
    if (soap_action == "http://example.com/MyAction") {
        return handle_my_action(request);
    }
    throw std::runtime_error("Unknown action");
});
```

## Options

```cpp
xb::service::http_listener_options opts;
opts.bind_address = "127.0.0.1";  // localhost only
opts.port = 0;                     // OS-assigned port
opts.path = "/";
opts.backlog = 16;

xb::service::http_listener server(opts);
auto port = server.listening_port();  // actual assigned port
```

| Option | Type | Default | Description |
|--------|------|---------|-------------|
| `bind_address` | `string` | `"127.0.0.1"` | IP address to bind to |
| `port` | `uint16_t` | `8080` | Port number (0 for OS-assigned) |
| `path` | `string` | `"/"` | URL path to serve on |
| `backlog` | `int` | `16` | TCP listen backlog |
| `max_request_bytes` | `size_t` | 16 MiB | Larger request bodies receive HTTP 413 |

## Shutdown

Call `stop()` from another thread to shut down the listener:

```cpp
xb::service::http_listener server({.port = 8080});

std::thread server_thread([&] {
    server.serve(my_handler);
});

// ... later ...
server.stop();
server_thread.join();
```

## Error Handling

The listener automatically converts exceptions to SOAP faults:

- If the handler throws `std::exception`, the listener returns an HTTP 500
  response with a SOAP fault containing the exception message
- Non-POST requests receive HTTP 405
- Malformed requests receive HTTP 400

## SOAP Version Detection

The listener detects the SOAP version from the incoming Content-Type:

| Content-Type | Detected Version | SOAPAction Source |
|-------------|-----------------|-------------------|
| `text/xml` | SOAP 1.1 | `SOAPAction` HTTP header |
| `application/soap+xml` | SOAP 1.2 | `action` parameter in Content-Type |

## Local round trip

This example echoes a SOAP envelope on loopback. The default HTTP client
blocks private destinations. Allow them only for this local client and
disable redirects to keep the request on the selected endpoint.

```cpp
#include <xb/http_listener.hpp>
#include <xb/http_transport.hpp>
#include <string>
#include <thread>

int main() {
    xb::service::http_listener server({.port = 0});
    std::jthread worker([&](std::stop_token stop) {
        std::stop_callback shutdown(stop, [&] { server.stop(); });
        server.serve([](const std::string&, const xb::soap::envelope& request) {
            return request;
        });
    });

    xb::service::http_options opts;
    opts.follow_redirects = false;
    opts.block_private_destinations = false;
    xb::service::http_transport client(opts);
    auto endpoint = "http://127.0.0.1:" + std::to_string(server.listening_port());
    xb::soap::envelope request;
    request.body.push_back({xb::qname{"urn:example", "Ping"}, {}, {}});
    auto response = client.call(endpoint, "urn:example:ping", request);
    return response.body == request.body ? 0 : 1;
}
```

See `examples/wsdl-client/` for a complete working example with typed
request/response marshalling and fault handling.

## Listener Interface

`http_listener` implements the abstract `soap_listener` interface:

```cpp
namespace xb::service {
    using soap_handler =
        std::function<soap::envelope(const std::string& soap_action,
                                     const soap::envelope& request)>;

    class soap_listener {
    public:
        virtual ~soap_listener() = default;
        virtual void serve(soap_handler handler) = 0;
        virtual void stop() = 0;
    };
}
```

You can implement `soap_listener` with a different HTTP server library
(e.g., Boost.Beast, cpp-httplib) if you need features beyond what the
built-in listener provides (TLS termination, thread pools, HTTP/2, etc.).
