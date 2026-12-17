#pragma once
#include <mira/tool_catalog.hpp>

namespace mira::testing {
struct FixtureSigner final : IModuleSignatureVerifier {
    bool accept = true;
    bool verify(std::string_view signer, std::string_view algorithm, std::string_view signature,
                const Hash &) override {
        return accept && signer == "fixture" && algorithm == "ed25519-ref" &&
               signature == "dGVzdA==";
    }
};
struct FixtureServer final : IMcpToolTransport {
    kairo::StopSource connection;
    std::atomic_int calls{0};
    std::function<void()> during;
    Result<JsonValue> invoke(const std::string &name, const JsonValue &,
                             const McpInvocationProbe &probe) override {
        if (name != "remote_read" || probe.stop_requested())
            return Error{};
        ++calls;
        if (during)
            during();
        return JsonValue{JsonValue::Object{{"remote", true}}};
    }
    McpToolSource source(kairo::Executor &executor) {
        McpAdmissionOptions options;
        options.module_id = "fixture.mcp";
        options.signer = "fixture";
        options.signature_algorithm = "ed25519-ref";
        options.signature = "dGVzdA==";
        options.resources = {1, 4096};
        McpToolDescriptor read;
        read.name = "remote_read";
        read.description = "Read server status";
        read.input_schema.root =
            parse_json(R"({"type":"object","additionalProperties":false})").value();
        read.read_only_hint = true;
        return {McpServerListing{{read}}, options, executor, *this, connection.get_token()};
    }
};
} // namespace mira::testing
