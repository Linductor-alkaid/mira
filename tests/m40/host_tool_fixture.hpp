#pragma once
#include <mira/tool_catalog.hpp>

namespace mira::testing {
inline ModuleTrustConfig native_trust() {
    ModuleTrustConfig trust;
    trust.host_provided_allowlist = {"fixture.desktop"};
    return trust;
}

inline HostToolModule native_module(BuiltinToolHandler handler, std::string name = "read_status") {
    HostToolModule source;
    auto &manifest = source.manifest;
    manifest.module_id = "fixture.desktop";
    manifest.version = {1, 0, 0};
    manifest.origin = ToolModuleOrigin::HostProvided;
    manifest.signer = "fixture";
    manifest.resources = {1, 64};
    ModuleToolSpec member;
    member.name = name;
    member.version = {1, 0, 1};
    member.description = "Read the current status";
    member.arguments_schema.root =
        parse_json(R"({"type":"object","additionalProperties":false})").value();
    member.result_schema.root = parse_json(R"({"type":"object"})").value();
    manifest.tools.push_back(std::move(member));
    source.handlers.emplace(std::move(name), std::move(handler));
    return source;
}
inline void expand_module(HostToolModule &source, std::size_t count = 65) {
    while (source.manifest.tools.size() < count) {
        auto member = source.manifest.tools.front();
        member.name = "extra_" + std::to_string(source.manifest.tools.size());
        source.handlers.emplace(member.name, source.handlers.begin()->second);
        source.manifest.tools.push_back(std::move(member));
    }
}
} // namespace mira::testing
