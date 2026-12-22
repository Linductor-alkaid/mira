#include <mira/adapters/net/mcp_digest.hpp>

#include <mira/json.hpp>

#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

namespace {
bool positive(std::string_view text, auto &value) {
    const auto *end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end && value > 0;
}

} // namespace

int main(int argc, char **argv) {
    std::uint32_t slots = 0;
    std::uint64_t bytes = 0;
    if (argc != 6 || !positive(argv[3], slots) || !positive(argv[4], bytes)) {
        std::cerr
            << "usage: mira_mcp_digest MODULE SIGNER MAX_CONCURRENT MAX_RESULT_BYTES TOOLS.json\n";
        return 2;
    }
    std::ifstream file(argv[5], std::ios::binary);
    std::string data(mira::JsonLimits{}.max_document_bytes + 1, '\0');
    file.read(data.data(), static_cast<std::streamsize>(data.size()));
    if (file.bad() || !file.eof())
        return 1;
    data.resize(static_cast<std::size_t>(file.gcount()));
    auto digest = mira::adapters::net::mcp_manifest_digest(argv[1], argv[2], slots, bytes, data);
    if (!digest) {
        std::cerr << "MCP manifest validation failed\n";
        return 1;
    }
    std::cout << digest.value().to_string() << std::endl;
    return std::cout ? 0 : 1;
}
