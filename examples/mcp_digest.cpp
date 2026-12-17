#include <mira/adapters/net/mcp_client_session.hpp>

#include <mira/tool_catalog.hpp>

#include <charconv>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

namespace {
bool positive(std::string_view text, auto &value) {
    const auto *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end && value > 0;
}

bool read_tools(const char *path, mira::McpServerListing &listing) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return false;
    std::string data(mira::JsonLimits{}.max_document_bytes + 1, '\0');
    file.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (file.bad() || !file.eof())
        return false;
    data.resize(static_cast<std::size_t>(file.gcount()));
    auto parsed = mira::parse_json(data);
    if (!parsed || !parsed.value().is_array())
        return false;
    const auto &tools = *parsed.value().as_array();
    if (tools.empty() || tools.size() > mira::kDefaultMcpAdmissionLimits.max_descriptors)
        return false;
    for (const auto &entry : tools) {
        auto tool = mira::adapters::net::parse_mcp_tool_descriptor(entry);
        if (!tool || mira::ToolCatalog::reserved_name(tool.value().name))
            return false;
        listing.tools.push_back(std::move(tool).value());
    }
    return true;
}
} // namespace

int main(int argc, char **argv) {
    mira::McpAdmissionOptions options;
    if (argc != 6 || !positive(argv[3], options.resources.max_total_concurrent_invocations) ||
        !positive(argv[4], options.resources.max_total_result_bytes)) {
        std::cerr
            << "usage: mira_mcp_digest MODULE SIGNER MAX_CONCURRENT MAX_RESULT_BYTES TOOLS.json\n";
        return 2;
    }
    options.module_id = argv[1];
    options.signer = argv[2];
    options.signature_algorithm = "ed25519";
    options.signature = "pending"; // Required by conversion, excluded from the digest.
    mira::McpServerListing listing;
    if (!read_tools(argv[5], listing)) {
        std::cerr << "expected a complete reviewed tools/list array\n";
        return 1;
    }
    auto manifest =
        mira::convert_mcp_listing_to_module(listing, options, mira::CapabilityCatalog::core());
    if (!manifest) {
        std::cerr << "MCP manifest validation failed\n";
        return 1;
    }
    std::cout << mira::tool_module_unsigned_manifest_digest(manifest.value()).to_string()
              << std::endl;
    return std::cout ? 0 : 1;
}
