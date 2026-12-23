#include <mira/managed_conversation.hpp>

namespace mira {

Result<std::unique_ptr<ManagedConversation>> ManagedConversation::open(ServiceConfig) {
    // DEC-321: never reinterpret a synchronous turn as a durable intake receipt.
    Error unavailable;
    unavailable.code = ErrorCode::UnsupportedCapability;
    unavailable.domain = "mira.service";
    unavailable.safe_message = "Persistent intake is not available in this contract-only build";
    return unavailable;
}

} // namespace mira
