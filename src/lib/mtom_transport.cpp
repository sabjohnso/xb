#include <xb/mtom_transport.hpp>

#include "curl_security.hpp"

#include <xb/expat_reader.hpp>
#include <xb/mime_multipart.hpp>
#include <xb/soap_envelope.hpp>
#include <xb/xop.hpp>

namespace xb::service {

  namespace {

    soap::envelope
    parse_envelope(const std::string& xml) {
      expat_reader reader(xml);
      reader.read();
      return soap::read_envelope(reader);
    }

    bool
    is_multipart(const std::string& content_type) {
      return content_type.find("multipart/related") != std::string::npos;
    }

  } // namespace

  struct mtom_transport::impl {
    detail::curl_backend backend;
    http_options http_opts;
    mtom_options mtom_opts;

    impl(http_options ho, mtom_options mo)
        : http_opts(std::move(ho)), mtom_opts(std::move(mo)) {}
  };

  detail::post_request<std::vector<std::byte>>
  detail::mtom_post(const soap::envelope& request, const std::string& action,
                    std::size_t threshold) {
    auto mp = xop::to_multipart(xop::optimize(request, threshold));
    return {mime::mtom_content_type(mp.boundary, "root@xb.generated"), action,
            mime::serialize_multipart(mp)};
  }

  mtom_transport::mtom_transport(http_options http_opts, mtom_options mtom_opts)
      : impl_(std::make_unique<impl>(std::move(http_opts),
                                     std::move(mtom_opts))) {}

  mtom_transport::~mtom_transport() = default;
  mtom_transport::mtom_transport(mtom_transport&&) noexcept = default;
  mtom_transport&
  mtom_transport::operator=(mtom_transport&&) noexcept = default;

  soap::envelope
  mtom_transport::call(const std::string& endpoint,
                       const std::string& soap_action,
                       const soap::envelope& request) {
    auto resp = detail::send_post(
        impl_->backend, endpoint, impl_->http_opts,
        detail::mtom_post(request, soap_action,
                          impl_->mtom_opts.optimization_threshold));

    if (resp.status_code < 200 || resp.status_code >= 300) {
      if (resp.status_code == 500 && !resp.body.empty()) {
        try {
          return parse_envelope(resp.body);
        } catch (...) {
          // Not valid SOAP -- fall through to throw
        }
      }
      throw transport_error("HTTP " + std::to_string(resp.status_code) + ": " +
                            resp.body);
    }

    if (resp.body.empty()) {
      soap::envelope empty;
      empty.version = request.version;
      return empty;
    }

    // Check if response is MTOM multipart
    if (is_multipart(resp.content_type)) {
      auto boundary = mime::extract_boundary(resp.content_type);
      if (!boundary.empty()) {
        std::vector<std::byte> resp_bytes;
        for (char c : resp.body) {
          resp_bytes.push_back(static_cast<std::byte>(c));
        }
        auto resp_mp = mime::parse_multipart(resp_bytes, boundary);
        auto resp_mtom = xop::from_multipart(resp_mp);
        return xop::deoptimize(resp_mtom);
      }
    }

    // Plain XML response
    return parse_envelope(resp.body);
  }

} // namespace xb::service
