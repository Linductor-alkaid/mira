#pragma once

#include <mira/basic_tool_adapter.hpp>
#include <mira/tool_executor.hpp>

#include <optional>
#include <string_view>

namespace mira {

[[nodiscard]] bool is_basic_tool(std::string_view name) noexcept;

struct BasicToolOperations final : BasicToolAdapter {
    // Add to the same unpublished task view as catalog tools. Discard the
    // view on error; publish it to the loop only after assembly succeeds.
    [[nodiscard]] Result<void> bind(BuiltinToolRegistry &view, const OperationContext &work) &&;
};

} // namespace mira
