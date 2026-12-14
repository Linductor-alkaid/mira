#pragma once

#include <mira/memory_contracts.hpp>

namespace mira::memory_scope_detail {
inline MemoryScope session_scope(TenantId tenant, SessionId session) {
    const auto tenant_text = tenant.to_string();
    return {MemoryScopeKind::Session,
            digest_string("mira.memory.session.v1/" + tenant_text + "/" + session.to_string())
                .to_string(),
            tenant_text};
}
} // namespace mira::memory_scope_detail
