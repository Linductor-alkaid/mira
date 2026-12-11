#pragma once

#include <mira/model_gateway.hpp>

#include <cstddef>
#include <utility>
#include <vector>

namespace mira::example {

// The serial host waits for run() to finish before draining the receipts.
// Gateway only collects receipts here. The host writes them with the work's authorization.
template <class Run>
[[nodiscard]] auto collect_memory_use(ModelGateway &gateway, std::size_t max_receipts, Run run) {
    std::vector<MemoryUseReceipt> receipts;
    receipts.reserve(max_receipts);
    struct ResetSink {
        ModelGateway &gateway;
        ~ResetSink() { gateway.set_memory_use_sink({}); }
    } reset{gateway};
    gateway.set_memory_use_sink([&](const MemoryUseReceipt &receipt) -> Result<void> {
        if (receipts.size() == max_receipts) {
            Error error;
            error.code = ErrorCode::ResourceExhausted;
            error.safe_message = "memory use receipt buffer is full";
            return error;
        }
        receipts.push_back(receipt);
        return {};
    });
    auto result = run();
    return std::pair{std::move(result), std::move(receipts)};
}

} // namespace mira::example
