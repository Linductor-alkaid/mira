#pragma once

#include <mira/model_dialect.hpp>
#include <mira/model_transport.hpp>

#include <utility>

namespace mira::model_detail {

// Embedding and reranking use the same bounded, non-streaming HTTP exchange.
// The providers own their request payloads and response validation.
template <typename Profile>
[[nodiscard]] Result<std::string> post_retrieval_json(IHttpTransport &transport,
                                                      const Profile &profile, JsonValue body,
                                                      TransportTrace &last_trace) {
    TransportLimits limits;
    limits.deadlines = profile.deadlines;
    limits.max_redirects = profile.max_redirects;
    auto host = profile.endpoint_host();
    if (!host.empty())
        limits.allowed_hosts.push_back(std::move(host));
    limits.allow_private_endpoints = profile.allow_private_endpoint;

    HttpRequest request;
    request.method = "POST";
    request.keep_alive = false;
    request.url = profile.endpoint_url();
    request.headers.emplace_back("Content-Type", "application/json");
    request.headers.emplace_back("Accept", "application/json");
    request.authorization = profile.credential;
    request.credential_scheme = HttpCredentialScheme::Bearer;
    request.body = to_json_string(body);

    TransportTrace trace;
    std::string response_body;
    const auto exchange = transport.execute(
        request, limits, OperationContext{},
        [&response_body](std::string_view chunk) { response_body.append(chunk); }, trace);
    last_trace = trace;
    if (!exchange)
        return exchange.error();
    const auto &response = exchange.value();
    if (response.status < 200 || response.status >= 300)
        return map_http_error_status({response.status, response.headers, std::move(response_body)});
    return response_body;
}

} // namespace mira::model_detail
