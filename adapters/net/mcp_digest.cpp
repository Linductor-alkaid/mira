#include <mira/adapters/net/mcp_client_session.hpp>
#include <mira/adapters/net/mcp_digest.hpp>

#include <utility>

namespace mira::adapters::net {

Result<Sha256Digest> mcp_manifest_digest(std::string_view module, std::string_view signer,
                                         std::uint32_t max_concurrent,
                                         std::uint64_t max_result_bytes,
                                         std::string_view document) {
    Error invalid;
    invalid.code = ErrorCode::InvalidArgument;
    invalid.safe_message = "Expected a complete reviewed MCP tools/list array and positive limits";
    auto parsed = parse_json(document);
    if (!parsed || !parsed.value().is_array() || !max_concurrent || !max_result_bytes)
        return invalid;
    const auto &tools = *parsed.value().as_array();
    if (tools.empty() || tools.size() > kDefaultMcpAdmissionLimits.max_descriptors)
        return invalid;
    McpServerListing listing;
    ExternalToolNames names;
    for (const auto &entry : tools) {
        auto tool = parse_mcp_tool_descriptor(entry);
        if (!tool || !names.insert(tool.value().name))
            return invalid;
        listing.tools.push_back(std::move(tool).value());
    }
    McpAdmissionOptions options;
    options.module_id = module;
    options.signer = signer;
    options.signature_algorithm = "ed25519";
    options.signature = "pending"; // Required by conversion, excluded from the digest.
    options.resources.max_total_concurrent_invocations = max_concurrent;
    options.resources.max_total_result_bytes = max_result_bytes;
    auto manifest = convert_mcp_listing_to_module(listing, options, CapabilityCatalog::core());
    if (!manifest)
        return invalid;
    return tool_module_unsigned_manifest_digest(manifest.value());
}

} // namespace mira::adapters::net
