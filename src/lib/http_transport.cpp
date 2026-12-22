#include <xb/http_transport.hpp>

#include "curl_security.hpp"

#include <xb/expat_reader.hpp>
#include <xb/ostream_writer.hpp>
#include <xb/soap_envelope.hpp>

#include <sstream>

namespace xb::service {

  namespace {

    std::string
    soap_content_type(soap::soap_version version,
                      const std::string& soap_action) {
      if (version == soap::soap_version::v1_2) {
        std::string ct = "application/soap+xml; charset=utf-8";
        if (!soap_action.empty()) { ct += "; action=\"" + soap_action + "\""; }
        return ct;
      }
      return "text/xml; charset=utf-8";
    }

    std::string
    serialize_envelope(const soap::envelope& env) {
      std::ostringstream os;
      ostream_writer writer(os);
      soap::write_envelope(writer, env);
      return os.str();
    }

    soap::envelope
    parse_envelope(const std::string& xml) {
      expat_reader reader(xml);
      reader.read(); // advance to first element
      return soap::read_envelope(reader);
    }

  } // namespace

  struct http_transport::impl {
    detail::curl_backend backend;
    http_options opts;

    explicit impl(http_options o) : opts(std::move(o)) {}
  };

  detail::post_request<std::string>
  detail::soap_post(const soap::envelope& request, const std::string& action) {
    return {soap_content_type(request.version, action),
            request.version == soap::soap_version::v1_1 ? action : "",
            serialize_envelope(request)};
  }

  http_transport::http_transport(http_options opts)
      : impl_(std::make_unique<impl>(std::move(opts))) {}

  http_transport::~http_transport() = default;

  http_transport::http_transport(http_transport&&) noexcept = default;

  http_transport&
  http_transport::operator=(http_transport&&) noexcept = default;

  soap::envelope
  http_transport::call(const std::string& endpoint,
                       const std::string& soap_action,
                       const soap::envelope& request) {
    auto resp = detail::send_post(impl_->backend, endpoint, impl_->opts,
                                  detail::soap_post(request, soap_action));

    if (resp.status_code < 200 || resp.status_code >= 300) {
      // SOAP faults may come as 500 with a valid SOAP envelope
      if (resp.status_code == 500 && !resp.body.empty()) {
        try {
          return parse_envelope(resp.body);
        } catch (...) {
          // Not valid SOAP — fall through to throw
        }
      }
      throw transport_error("HTTP " + std::to_string(resp.status_code) + ": " +
                            resp.body);
    }

    if (resp.body.empty()) {
      // One-way operations may return empty body
      soap::envelope empty;
      empty.version = request.version;
      return empty;
    }

    return parse_envelope(resp.body);
  }

} // namespace xb::service

xb::schema_transports
xb::make_schema_transports(transport_fn local,
                           const service::http_options& options) {
  return {std::move(local),
          [options](const std::string& url) {
            service::detail::curl_backend backend;
            return service::detail::schema_get(backend, url, options);
          },
          options.max_redirects};
}
