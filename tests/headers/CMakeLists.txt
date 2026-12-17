cmake_minimum_required(VERSION 3.20)
project(MiraHeaderCheck LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

foreach(HEADER IN ITEMS
        mira/version.hpp
        mira/environment.hpp
        mira/runtime_baseline.hpp
        mira/core_contracts.hpp
        mira/coordinates.hpp
        mira/observation.hpp
        mira/observation_pipeline.hpp
        mira/event_store.hpp
        mira/action_journal.hpp
        mira/verified_fact.hpp
        mira/content_markers.hpp
        mira/model_context_admission.hpp
        mira/memory_agent.hpp
        mira/extraction_model_provider.hpp
        mira/social_mention_inference.hpp
        mira/tool_module_mcp.hpp
        mira/tool_catalog.hpp
        mira/managed_conversation.hpp
        mira/goal_dispatch_poller.hpp
        mira/embedding_math.hpp
        mira/embedding_provider.hpp
        mira/reranker_provider.hpp
        mira/hybrid_retrieval_wiring.hpp
        mira/action_dispatcher.hpp
        mira/artifact_store.hpp
        mira/security.hpp
        mira/text_segmentation.hpp
        mira/replay.hpp
        mira/runtime.hpp
        mira/adapters/simulator/simulator_environment.hpp
        mira/adapters/android/host_dispatcher.hpp
        mira/adapters/android/android_host_adapter.hpp
        mira/adapters/net/mbedtls_tls.hpp
        mira/adapters/net/openssl_tls.hpp
        mira/adapters/net/socket_transport.hpp
        mira/workflow_ir.hpp
        mira/workflow_run.hpp
        mira/workflow_versioning.hpp
        mira/workflow_events.hpp
        mira/workflow_tools.hpp
        mira/workflow_compiler.hpp
        mira/workflow_runtime.hpp
        mira/workflow_recovery.hpp)
    string(REPLACE "/" "_" TARGET_NAME "${HEADER}")
    string(REPLACE "." "_" TARGET_NAME "${TARGET_NAME}")
    set(SOURCE_FILE "${CMAKE_CURRENT_BINARY_DIR}/${TARGET_NAME}.cpp")
    file(WRITE "${SOURCE_FILE}" "#include <${HEADER}>\nint main() { return 0; }\n")
    add_executable("header_${TARGET_NAME}" "${SOURCE_FILE}")
    target_include_directories("header_${TARGET_NAME}" PRIVATE "${MIRA_INCLUDE_DIR}")
    # Mirror the public worker and cancellation types in the network and MCP APIs.
    # Keep other headers independently compilable without the kairo include path.
    if(HEADER MATCHES "^mira/(adapters/net/|tool_module_mcp[.]hpp$|tool_catalog[.]hpp$|managed_conversation[.]hpp$)")
        target_include_directories("header_${TARGET_NAME}" SYSTEM PRIVATE
            "${KAIRO_INCLUDE_DIR}")
    endif()
endforeach()
