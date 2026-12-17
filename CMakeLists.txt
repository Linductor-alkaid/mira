cmake_minimum_required(VERSION 3.20)

project(Mira VERSION 0.1.0 LANGUAGES CXX)

if(ANDROID)
    if(NOT CMAKE_ANDROID_ARCH_ABI MATCHES "^(arm64-v8a|x86_64)$")
        message(FATAL_ERROR
            "Mira Android preset resolved unexpected ABI: ${CMAKE_ANDROID_ARCH_ABI}")
    endif()
    if(NOT CMAKE_SYSTEM_VERSION VERSION_EQUAL "24")
        message(FATAL_ERROR
            "Mira Android preset resolved unexpected API level: ${CMAKE_SYSTEM_VERSION}")
    endif()
endif()

include(GNUInstallDirs)
include(CTest)
include(CMakePackageConfigHelpers)

option(MIRA_BUILD_TESTS "Build Mira tests" ${BUILD_TESTING})
option(MIRA_WARNINGS_AS_ERRORS "Treat Mira warnings as errors" ON)
option(MIRA_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(MIRA_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(MIRA_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(MIRA_ENABLE_CLANG_TIDY "Run clang-tidy while compiling Mira targets" OFF)
option(MIRA_WITH_PNG "Build the optional system-libpng adapter" OFF)
option(MIRA_WITH_OPENSSL "Build the OpenSSL-backed TLS channel adapter" ON)
option(MIRA_WITH_MBEDTLS "Build the pinned cross-platform Mbed TLS channel adapter" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(MiraWarnings)
include(MiraSanitizers)
include(MiraPlatform)

mira_report_platform()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MIRA_ENABLE_CLANG_TIDY)
    find_program(MIRA_CLANG_TIDY_EXECUTABLE NAMES clang-tidy REQUIRED)
endif()

# Executor is pinned as a git submodule. Mira owns its lifecycle but does not
# modify its build defaults globally or build its upstream tests here.
set(KAIRO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(KAIRO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(KAIRO_ENABLE_GPU OFF CACHE BOOL "" FORCE)
set(KAIRO_ENABLE_CUDA OFF CACHE BOOL "" FORCE)
set(KAIRO_ENABLE_OPENCL OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/kairo)

if(MIRA_WITH_MBEDTLS)
    set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
    add_subdirectory(third_party/mbedtls EXCLUDE_FROM_ALL)
    set_target_properties(mbedcrypto mbedx509 mbedtls everest p256m
        PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

# Pinned SQLite amalgamation backing the durable state stores (M4-06/M4-09).
add_subdirectory(third_party/sqlite)

# DEC-291: a build-tree integration, separate from the installed Core ABI.
set(MIRADOR_BUILD_TESTS OFF)
set(MIRADOR_BUILD_BENCHMARKS OFF)
set(MIRADOR_BUILD_EXAMPLES OFF)
add_subdirectory(third_party/mirador EXCLUDE_FROM_ALL)
add_library(mira_perception_mirador STATIC adapters/mirador/visual_session.cpp)
add_library(Mira::perception_mirador ALIAS mira_perception_mirador)
target_include_directories(mira_perception_mirador PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/adapters/mirador/include>")
target_link_libraries(mira_perception_mirador PUBLIC mirador::fusion)
target_compile_features(mira_perception_mirador PUBLIC cxx_std_20)
mira_enable_warnings(mira_perception_mirador)
mira_enable_sanitizers(mira_perception_mirador)

if(MIRA_ENABLE_ASAN)
    target_compile_options(kairo PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(kairo PRIVATE -fsanitize=address)
endif()
if(MIRA_ENABLE_UBSAN)
    target_compile_options(kairo PRIVATE -fsanitize=undefined -fno-omit-frame-pointer)
    target_link_options(kairo PRIVATE -fsanitize=undefined)
endif()
if(MIRA_ENABLE_TSAN)
    target_compile_options(kairo PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(kairo PRIVATE -fsanitize=thread)
endif()

add_library(mira_core
    src/runtime/runtime_baseline.cpp
    src/runtime/runtime.cpp
    src/runtime/task_recovery.cpp
    src/runtime/verified_fact.cpp
    src/runtime/context_memory_supervisor.cpp
    src/interaction/interaction_events.cpp
    src/interaction/task_completion.cpp
    src/interaction/task_admission.cpp
    src/interaction/input_ledger.cpp
    src/interaction/interaction_routing.cpp
    src/interaction/interaction_coordinator.cpp
    src/interaction/interaction_delivery.cpp
    src/interaction/interaction_artifacts.cpp
    src/interaction/interaction_restore.cpp
    src/interaction/interaction_recovery.cpp
    src/interaction/interaction_clarification.cpp
    src/interaction/interaction_context.cpp
    src/interaction/interaction_memory.cpp
    src/interaction/interaction_memory_settlement.cpp
    src/interaction/settled_memory_recovery.cpp
    src/interaction/interaction_memory_intent.cpp
    src/context/context_contracts.cpp
    src/context/context_manager.cpp
    src/context/context_retrieval.cpp
    src/context/context_rerank.cpp
    src/context/context_consolidation.cpp
    src/context/context_working_context.cpp
    src/context/context_working_context_fork.cpp
    src/context/context_curator.cpp
    src/context/context_working_context_auto.cpp
    src/context/context_working_context_promotion.cpp
    src/context/memory_contracts.cpp
    src/context/memory_query_contract.cpp
    src/context/skill_environment.cpp
    src/context/memory_legacy_add.cpp
    src/context/memory_recovery_key.cpp
    src/context/social_profile.cpp
    src/context/social_mention_extraction.cpp
    src/context/world_fact.cpp
    src/context/world_fact_recording.cpp
    src/context/world_fact_recovery_poller.cpp
    src/context/goal_calendar.cpp
    src/context/memory_consolidation.cpp
    src/context/extraction_model_provider.cpp
    src/context/memory_embedding.cpp
    src/context/memory_agent.cpp
    src/context/memory_agent_jobs.cpp
    src/context/memory_agent_record.cpp
    src/context/memory_agent_forget.cpp
    src/context/memory_agent_scope_forget.cpp
    src/context/memory_agent_model.cpp
    src/context/memory_agent_seams.cpp
    src/context/memory_agent_artifacts.cpp
    src/context/memory_agent_binding.cpp
    src/context/hybrid_retrieval_wiring.cpp
    src/context/memory_preference.cpp
    src/context/memory_preference_storage.cpp
    src/context/memory_preference_tool.cpp
    src/observation/coordinate_transform.cpp
    src/observation/observation.cpp
    src/observation/observation_pipeline.cpp
    src/storage/event_store.cpp
    src/storage/artifact_store.cpp
    src/storage/action_journal.cpp
    src/storage/checkpoint_store.cpp
    src/security/security.cpp
    src/replay/replay.cpp
    src/replay/stateful_replay.cpp
    src/support/json.cpp
    src/support/content_markers.cpp
    src/support/embedding_math.cpp
    src/support/periodic_recovery_timer.cpp
    src/support/task_state.cpp
    src/support/text_segmentation.cpp
    src/temporal/temporal_policy.cpp
    src/worldstate/scene_world.cpp
    src/worldstate/world_state.cpp
    src/worldstate/world_state_wire.cpp
    src/model/model_contracts.cpp
    src/model/model_profile.cpp
    src/model/model_digest.cpp
    src/model/model_schema.cpp
    src/model/model_dialect.cpp
    src/model/model_responses.cpp
    src/model/model_sse.cpp
    src/model/model_chat_sse.cpp
    src/model/model_anthropic.cpp
    src/model/model_anthropic_sse.cpp
    src/model/model_tool.cpp
    src/model/model_tool_wire.cpp
    src/model/provider_continuation.cpp
    src/model/model_budget.cpp
    src/model/model_supervisor.cpp
    src/model/model_provider.cpp
    src/model/embedding_provider.cpp
    src/model/reranker_provider.cpp
    src/model/model_upload.cpp
    src/model/model_gateway.cpp
    src/model/agent_persona.cpp
    src/model/agent_persona_suggestion.cpp
    src/model/model_context_admission.cpp
    src/model/model_replay.cpp
    src/model/tool_executor.cpp
    src/model/conversation_log.cpp
    src/model/agent_loop.cpp
    src/model/action_dispatcher.cpp
    src/model/conversation_loop.cpp
    src/model/conversation_continuation.cpp
    src/model/subagent.cpp
    src/model/subagent_child.cpp
    src/model/subagent_tool_session.cpp
    src/model/tool_discovery.cpp
    src/model/subagent_tools.cpp
    src/tool/tool_module.cpp
    src/tool/tool_module_registry.cpp
    src/tool/tool_module_exposure.cpp
    src/tool/tool_catalog.cpp
    src/tool/tool_module_mcp.cpp
)
add_library(Mira::core ALIAS mira_core)

# Workflow dual-path contract layer (M8, DEC-019..DEC-022), the stage-B
# execution runtime (M9), the stage-D compiler plane (M11, DEC-025/026) and
# the DEC-040 stable tool reference layer (workflow assets referencing tool
# exposure views):
# IR, run state view, versioning, event payloads, operation tool schemas,
# the WorkflowRuntime drive loop and the trajectory compiler with task
# induction. Step dispatch and verification observations route through the
# Executor (M9 §5); the executor stays a PRIVATE dependency so the installed
# contract surface is unchanged.
add_library(mira_workflow
    src/workflow/workflow_ir.cpp
    src/workflow/workflow_run.cpp
    src/workflow/workflow_versioning.cpp
    src/workflow/workflow_events.cpp
    src/workflow/workflow_tools.cpp
    src/workflow/workflow_runtime.cpp
    src/workflow/workflow_compiler.cpp
    src/workflow/workflow_trajectory_capture.cpp
    src/workflow/workflow_navigation.cpp
    src/workflow/workflow_learning.cpp
    src/workflow/workflow_recovery_memory.cpp
    src/workflow/workflow_skill_hint.cpp
    src/workflow/skill_hint_recovery_poller.cpp
    src/workflow/memory_recovery_host.cpp
    src/workflow/workflow_recovery.cpp
    src/workflow/tool_reference.cpp
    src/workflow/tool_skill.cpp
    src/workflow/tool_runtime_wiring.cpp
)
add_library(Mira::workflow ALIAS mira_workflow)
target_include_directories(mira_workflow
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_workflow PUBLIC Mira::core PRIVATE kairo::kairo)
target_include_directories(mira_workflow SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include"
)
target_compile_features(mira_workflow PUBLIC cxx_std_20)
mira_enable_warnings(mira_workflow)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_workflow PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
endif()
mira_enable_sanitizers(mira_workflow)
set_target_properties(mira_workflow PROPERTIES
    EXPORT_NAME workflow
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)


# Durable SQLite/WAL reference stores for checkpoints and long-term memory.
# Kept outside mira_core so the installed Core contract stays SQLite-free;
# public headers in include/mira never expose sqlite3 types.
add_library(mira_state_store
    src/storage/memory_capacity_vfs.cpp
    src/storage/sqlite_support.cpp
    src/storage/sqlite_store_open.cpp
    src/storage/sqlite_checkpoint_store.cpp
    src/storage/sqlite_memory_store.cpp
    src/storage/sqlite_conversation_index.cpp
    src/storage/sqlite_social_directory.cpp
    src/storage/social_message_inference.cpp
    src/storage/dialog_relationships.cpp
    src/storage/goal_commitment_recording.cpp
    src/storage/goal_commitment_model.cpp
    src/storage/sqlite_goal_commitment.cpp
    src/storage/sqlite_goal_store.cpp
    src/storage/sqlite_goal_plan_query.cpp
    src/storage/sqlite_goal_dispatch.cpp
    src/storage/sqlite_goal_occurrence.cpp
    src/storage/goal_dispatch_poller.cpp
    src/storage/coordinated_goal_dispatch.cpp
    src/storage/coordinated_goal_recovery.cpp
    src/storage/sqlite_goal_calendar.cpp
)
add_library(Mira::state_store ALIAS mira_state_store)
target_include_directories(mira_state_store
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_state_store
    PUBLIC Mira::core
    PRIVATE Mira::sqlite3 kairo::kairo
)
target_include_directories(mira_state_store SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include"
)
target_compile_features(mira_state_store PUBLIC cxx_std_20)
mira_enable_warnings(mira_state_store)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_state_store PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_state_store PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_state_store)
set_target_properties(mira_state_store PROPERTIES EXPORT_NAME state_store)

add_library(mira_memory_host
    src/host/durable_memory_recovery_host.cpp
    src/host/managed_conversation.cpp
    src/host/managed_turn_admission.cpp
    src/host/managed_conversation_open.cpp
    src/host/managed_conversation_commitments.cpp
    src/host/managed_conversation_follow_up.cpp
)
add_library(Mira::memory_host ALIAS mira_memory_host)
target_link_libraries(mira_memory_host PUBLIC Mira::workflow Mira::state_store PRIVATE kairo::kairo)
target_include_directories(mira_memory_host SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_memory_host)
mira_enable_sanitizers(mira_memory_host)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_memory_host PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
endif()
set_target_properties(mira_memory_host PROPERTIES EXPORT_NAME memory_host)

target_include_directories(mira_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_core PUBLIC kairo::kairo)
target_include_directories(mira_core SYSTEM PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include>"
)
target_compile_features(mira_core PUBLIC cxx_std_20)
mira_enable_warnings(mira_core)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_core PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_core PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_core)
set_target_properties(mira_core PROPERTIES
    EXPORT_NAME core
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
)

add_library(mira_simulator_adapter
    adapters/simulator/simulator_environment.cpp
)
add_library(Mira::simulator_adapter ALIAS mira_simulator_adapter)
target_include_directories(mira_simulator_adapter
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_simulator_adapter PUBLIC Mira::core)
target_compile_features(mira_simulator_adapter PUBLIC cxx_std_20)
mira_enable_warnings(mira_simulator_adapter)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_simulator_adapter PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*")
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_simulator_adapter PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_simulator_adapter)
set_target_properties(mira_simulator_adapter PROPERTIES EXPORT_NAME simulator_adapter)

add_library(mira_android_adapter
    adapters/android/host_dispatcher.cpp
    adapters/android/android_host_adapter.cpp
)
add_library(Mira::android_adapter ALIAS mira_android_adapter)
target_include_directories(mira_android_adapter
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_android_adapter PUBLIC Mira::core)
target_link_libraries(mira_android_adapter PRIVATE kairo::kairo)
target_include_directories(mira_android_adapter SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include"
)
target_compile_features(mira_android_adapter PUBLIC cxx_std_20)
mira_enable_warnings(mira_android_adapter)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_android_adapter PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*"
    )
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_android_adapter PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_android_adapter)
set_target_properties(mira_android_adapter PROPERTIES EXPORT_NAME android_adapter)

# Portable socket HTTP/SSE transport adapter (POSIX sockets + Winsock).
add_library(mira_net_transport
    adapters/net/mcp_client_session.cpp
    adapters/net/mcp_http_session.cpp
    adapters/net/socket_transport.cpp
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(CheckCXXSymbolExists)
    check_cxx_symbol_exists(posix_spawn_file_actions_addclosefrom_np "spawn.h" MIRA_HAS_MCP_STDIO)
    if(MIRA_HAS_MCP_STDIO)
        target_sources(mira_net_transport PRIVATE adapters/net/mcp_stdio_session.cpp)
        target_compile_definitions(mira_net_transport PUBLIC MIRA_HAS_MCP_STDIO=1)
    endif()
endif()
add_library(Mira::net_transport ALIAS mira_net_transport)
target_include_directories(mira_net_transport
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(mira_net_transport
    PUBLIC Mira::core
    PRIVATE kairo::kairo
)
target_include_directories(mira_net_transport SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include"
)
target_compile_features(mira_net_transport PUBLIC cxx_std_20)
mira_enable_warnings(mira_net_transport)
if(MIRA_ENABLE_CLANG_TIDY)
    set_property(TARGET mira_net_transport PROPERTY CXX_CLANG_TIDY
        "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*"
    )
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_net_transport PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_net_transport)
set_target_properties(mira_net_transport PROPERTIES EXPORT_NAME net_transport)
if(WIN32)
    target_link_libraries(mira_net_transport PRIVATE ws2_32)
endif()

if(MIRA_WITH_PNG)
    find_package(PNG 1.6 REQUIRED)
    add_library(mira_png_adapter adapters/image/png.cpp)
    add_library(Mira::png_adapter ALIAS mira_png_adapter)
    target_include_directories(mira_png_adapter PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_link_libraries(mira_png_adapter PUBLIC Mira::core PRIVATE PNG::PNG)
    target_compile_features(mira_png_adapter PUBLIC cxx_std_20)
    mira_enable_warnings(mira_png_adapter)
    mira_enable_sanitizers(mira_png_adapter)
    set_target_properties(mira_png_adapter PROPERTIES EXPORT_NAME png_adapter)
endif()

# Optional OpenSSL-backed TLS channel for https endpoints. Built only where
# OpenSSL development files exist and the platform combination is verified;
# everywhere else https fails closed at the transport boundary.
if(MIRA_WITH_OPENSSL AND UNIX AND NOT ANDROID)
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
        add_library(mira_openssl_transport
            adapters/net/openssl_tls.cpp
        )
        if(OPENSSL_VERSION VERSION_GREATER_EQUAL "1.1.1")
            target_sources(mira_openssl_transport PRIVATE adapters/net/openssl_module_verifier.cpp)
            target_compile_definitions(mira_openssl_transport PUBLIC MIRA_HAS_ED25519_VERIFIER=1)
        endif()
        add_library(Mira::openssl_transport ALIAS mira_openssl_transport)
        target_include_directories(mira_openssl_transport
            PUBLIC
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        )
        target_link_libraries(mira_openssl_transport
            PUBLIC Mira::core
            PRIVATE OpenSSL::SSL OpenSSL::Crypto kairo::kairo
        )
        target_include_directories(mira_openssl_transport SYSTEM PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include"
        )
        target_compile_features(mira_openssl_transport PUBLIC cxx_std_20)
        mira_enable_warnings(mira_openssl_transport)
        if(MIRA_ENABLE_CLANG_TIDY)
            set_property(TARGET mira_openssl_transport PROPERTY CXX_CLANG_TIDY
                "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*"
            )
        endif()
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(mira_openssl_transport PRIVATE -Wno-deprecated-declarations)
        endif()
        mira_enable_sanitizers(mira_openssl_transport)
        set_target_properties(mira_openssl_transport PROPERTIES EXPORT_NAME openssl_transport)
        message(STATUS "Mira: OpenSSL ${OPENSSL_VERSION} found; building the TLS channel adapter")
    else()
        message(STATUS "Mira: OpenSSL not found; https endpoints will fail closed")
    endif()
endif()

# Pinned cross-platform TLS channel. Mbed TLS owns no worker threads here: its
# nonblocking BIO callbacks operate on SocketHttpTransport's native socket and
# all waits remain on the Executor blocking-I/O worker.
if(MIRA_WITH_MBEDTLS)
    add_library(mira_mbedtls_transport SHARED
        adapters/net/mbedtls_tls.cpp
    )
    add_library(Mira::mbedtls_transport ALIAS mira_mbedtls_transport)
    target_include_directories(mira_mbedtls_transport
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    # Mbed TLS exposes C-style compatibility macros in public headers. Treat
    # the pinned dependency as a system include so Mira's C++ warning policy
    # does not turn upstream -Wold-style-cast diagnostics into build errors.
    target_include_directories(mira_mbedtls_transport SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mbedtls/include
    )
    target_link_libraries(mira_mbedtls_transport
        PUBLIC Mira::core
        PRIVATE MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto
    )
    target_compile_features(mira_mbedtls_transport PUBLIC cxx_std_20)
    mira_enable_warnings(mira_mbedtls_transport)
    if(MIRA_ENABLE_CLANG_TIDY)
        set_property(TARGET mira_mbedtls_transport PROPERTY CXX_CLANG_TIDY
            "${MIRA_CLANG_TIDY_EXECUTABLE};--warnings-as-errors=*"
        )
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(mira_mbedtls_transport PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(mira_mbedtls_transport)
    set_target_properties(mira_mbedtls_transport PROPERTIES
        EXPORT_NAME mbedtls_transport
        WINDOWS_EXPORT_ALL_SYMBOLS ON
    )
endif()

add_executable(mira_mcp_digest examples/mcp_digest.cpp)
target_link_libraries(mira_mcp_digest PRIVATE Mira::net_transport)
mira_enable_warnings(mira_mcp_digest)
mira_enable_sanitizers(mira_mcp_digest)

add_executable(mira_minimal_consumer examples/minimal_consumer.cpp)
# The TR0 (DEC-040) reference closure lives in the workflow library: the
# consumer links it transitively but never touches the Executor API.
target_link_libraries(mira_minimal_consumer PRIVATE
    Mira::core Mira::simulator_adapter Mira::workflow)
mira_enable_warnings(mira_minimal_consumer)
mira_enable_sanitizers(mira_minimal_consumer)
# M7-TM0-G6: the minimal consumer exercises the tool module contract closure
# (exit code 7 on failure) alongside its baseline smoke path.
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_minimal_consumer_test COMMAND mira_minimal_consumer)
    set_tests_properties(mira_minimal_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 60)
endif()

# Stateful agent beta example (M4-18): durable stores are in-tree targets.
add_executable(mira_stateful_consumer examples/stateful_agent_consumer.cpp)
target_link_libraries(mira_stateful_consumer PRIVATE
    Mira::core Mira::state_store kairo::kairo)
target_include_directories(mira_stateful_consumer SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_stateful_consumer)
mira_enable_sanitizers(mira_stateful_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_stateful_consumer_test COMMAND mira_stateful_consumer)
    set_tests_properties(mira_stateful_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 60)
    add_test(NAME mira_stateful_consumer_restart_test
        COMMAND "${CMAKE_COMMAND}"
            -DCONSUMER=$<TARGET_FILE:mira_stateful_consumer>
            -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/support/stateful_consumer_restart.cmake")
    set_tests_properties(mira_stateful_consumer_restart_test PROPERTIES LABELS "consumer;m4" TIMEOUT 300)
endif()

# Independent offline compositions (MNT-202611-06, DEC-086).
foreach(host IN ITEMS workflow_runtime context_assembly recovery_planner)
    add_executable(mira_${host}_host_consumer examples/${host}_host_consumer.cpp)
    target_link_libraries(mira_${host}_host_consumer PRIVATE
        Mira::core Mira::simulator_adapter Mira::state_store Mira::workflow kairo::kairo)
    target_include_directories(mira_${host}_host_consumer SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(mira_${host}_host_consumer)
    mira_enable_sanitizers(mira_${host}_host_consumer)
    if(MIRA_BUILD_TESTS)
        add_test(NAME mira_${host}_host_consumer_test COMMAND mira_${host}_host_consumer)
        set_tests_properties(mira_${host}_host_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 30)
    endif()
endforeach()
if(TARGET mira_mbedtls_transport)
    add_executable(mira_memory_chat examples/memory_chat.cpp)
    target_link_libraries(mira_memory_chat PRIVATE Mira::memory_host Mira::simulator_adapter
        Mira::net_transport Mira::mbedtls_transport kairo::kairo)
    target_include_directories(mira_memory_chat PRIVATE ${PROJECT_SOURCE_DIR}/src/host)
    target_include_directories(mira_memory_chat SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
    mira_enable_warnings(mira_memory_chat)
    mira_enable_sanitizers(mira_memory_chat)
endif()

add_executable(mira_memory_agent_host_consumer examples/memory_agent_host_consumer.cpp)
target_link_libraries(mira_memory_agent_host_consumer PRIVATE Mira::core Mira::state_store Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_memory_agent_host_consumer SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_memory_agent_host_consumer)
mira_enable_sanitizers(mira_memory_agent_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_memory_agent_host_consumer_test COMMAND mira_memory_agent_host_consumer)
    set_tests_properties(mira_memory_agent_host_consumer_test PROPERTIES LABELS "consumer;m30;m36" TIMEOUT 30)
endif()

# MNT-202611-EP (DEC-111): offline embedding producer chain - provider over a
# scripted transport, supervisor-driven repair, recall with the semantic prior
# and the degrade round.
# MNT-202611-HR (DEC-112): offline reranker chain - Layer 1 retrieval over an
# in-memory index, OpenAiCompatibleReranker over a scripted transport, and the
# contract degrade round.
add_executable(mira_reranker_host_consumer examples/reranker_host_consumer.cpp)
target_link_libraries(mira_reranker_host_consumer PRIVATE Mira::core kairo::kairo)
target_include_directories(mira_reranker_host_consumer SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_reranker_host_consumer)
mira_enable_sanitizers(mira_reranker_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_reranker_host_consumer_test
             COMMAND mira_reranker_host_consumer)
    set_tests_properties(mira_reranker_host_consumer_test
                         PROPERTIES LABELS "consumer" TIMEOUT 30)
endif()

# MNT-202611-HRW (DEC-113): offline one-call hybrid wiring chain - store-side
# E-configuration, provider legs over one scripted transport, repair, semantic
# recall, a Layer 2 rerank through the stack routing and the degrade round.
add_executable(mira_hybrid_retrieval_host_consumer examples/hybrid_retrieval_host_consumer.cpp)
target_link_libraries(mira_hybrid_retrieval_host_consumer PRIVATE
    Mira::core Mira::state_store kairo::kairo)
target_include_directories(mira_hybrid_retrieval_host_consumer SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_hybrid_retrieval_host_consumer)
mira_enable_sanitizers(mira_hybrid_retrieval_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_hybrid_retrieval_host_consumer_test
             COMMAND mira_hybrid_retrieval_host_consumer)
    set_tests_properties(mira_hybrid_retrieval_host_consumer_test
                         PROPERTIES LABELS "consumer" TIMEOUT 60)
endif()

# MNT-202611-ME (DEC-114): offline extraction supply chain - one-call wiring,
# consolidate() with deterministic + model candidates through one policy
# pipeline, explicit approval of the pending preference, and the degrade round.
add_executable(mira_extraction_supply_host_consumer examples/extraction_supply_host_consumer.cpp)
target_link_libraries(mira_extraction_supply_host_consumer PRIVATE
    Mira::core Mira::state_store kairo::kairo)
target_include_directories(mira_extraction_supply_host_consumer SYSTEM PRIVATE
    ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_extraction_supply_host_consumer)
mira_enable_sanitizers(mira_extraction_supply_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_extraction_supply_host_consumer_test
             COMMAND mira_extraction_supply_host_consumer)
    set_tests_properties(mira_extraction_supply_host_consumer_test
                         PROPERTIES LABELS "consumer" TIMEOUT 60)
endif()

# M29 durable interaction recovery and read-only backfill, offline.
add_executable(mira_interaction_recovery_host_consumer examples/interaction_recovery_host_consumer.cpp)
target_link_libraries(mira_interaction_recovery_host_consumer PRIVATE Mira::core Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_interaction_recovery_host_consumer SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_interaction_recovery_host_consumer)
mira_enable_sanitizers(mira_interaction_recovery_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_interaction_recovery_host_consumer_test COMMAND mira_interaction_recovery_host_consumer)
    set_tests_properties(mira_interaction_recovery_host_consumer_test PROPERTIES LABELS "consumer;m29" TIMEOUT 30)
endif()

# M35 autonomous directory and verified workspace publication, offline.
add_executable(mira_subagent_tool_host_consumer examples/subagent_tool_host_consumer.cpp)
target_link_libraries(mira_subagent_tool_host_consumer PRIVATE Mira::core kairo::kairo)
target_include_directories(mira_subagent_tool_host_consumer SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include)
mira_enable_warnings(mira_subagent_tool_host_consumer)
mira_enable_sanitizers(mira_subagent_tool_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_subagent_tool_host_consumer_test COMMAND mira_subagent_tool_host_consumer)
    set_tests_properties(mira_subagent_tool_host_consumer_test PROPERTIES LABELS "consumer;m35" TIMEOUT 30)
endif()

# M34 managed delegation consumer; no network or device input.
add_executable(mira_subagent_host_consumer examples/subagent_host_consumer.cpp)
target_link_libraries(mira_subagent_host_consumer PRIVATE Mira::core kairo::kairo)
target_include_directories(mira_subagent_host_consumer SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_subagent_host_consumer)
mira_enable_sanitizers(mira_subagent_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_subagent_host_consumer_test COMMAND mira_subagent_host_consumer)
    set_tests_properties(mira_subagent_host_consumer_test PROPERTIES LABELS "consumer;m34" TIMEOUT 30)
endif()

# Runtime routing metrics and command-result diagnostics (MNT-202611-08, DEC-085).
add_executable(mira_runtime_scheduling_host_consumer examples/runtime_scheduling_host_consumer.cpp)
target_link_libraries(mira_runtime_scheduling_host_consumer PRIVATE
    Mira::core Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_runtime_scheduling_host_consumer SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_runtime_scheduling_host_consumer)
mira_enable_sanitizers(mira_runtime_scheduling_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_runtime_scheduling_host_consumer_test COMMAND mira_runtime_scheduling_host_consumer)
    set_tests_properties(mira_runtime_scheduling_host_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 30)
endif()
# Offline price policy and settlement example (MNT-202611-07, DEC-084).
add_executable(mira_model_price_host_consumer examples/model_price_host_consumer.cpp)
target_link_libraries(mira_model_price_host_consumer PRIVATE Mira::core kairo::kairo)
target_include_directories(mira_model_price_host_consumer SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_model_price_host_consumer)
mira_enable_sanitizers(mira_model_price_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_model_price_host_consumer_test COMMAND mira_model_price_host_consumer)
    set_tests_properties(mira_model_price_host_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 30)
endif()
# Working Context host integration example (M25, DEC-045): the reference host
# for the AgentLoop snapshot supply seam — explicit W3/W4/W5 orchestration
# (on_signal/flush, promotion submit, fork/merge) around a seam-wired loop
# with the curation and promotion planes routed through the supervisor.
add_executable(mira_working_context_host_consumer examples/working_context_host_consumer.cpp)
add_executable(mira_verified_fact_host_consumer examples/verified_fact_host_consumer.cpp)
target_link_libraries(mira_verified_fact_host_consumer PRIVATE Mira::core Mira::state_store Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_verified_fact_host_consumer SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_verified_fact_host_consumer)
mira_enable_sanitizers(mira_verified_fact_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_verified_fact_host_consumer_test COMMAND mira_verified_fact_host_consumer)
    set_tests_properties(mira_verified_fact_host_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 30)
endif()
add_executable(mira_journaled_action_consumer examples/journaled_action_consumer.cpp)
target_link_libraries(mira_journaled_action_consumer PRIVATE Mira::core Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_journaled_action_consumer SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_journaled_action_consumer)
mira_enable_sanitizers(mira_journaled_action_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_journaled_action_consumer_test COMMAND mira_journaled_action_consumer)
    set_tests_properties(mira_journaled_action_consumer_test PROPERTIES LABELS "consumer" TIMEOUT 30)
endif()
target_link_libraries(mira_working_context_host_consumer PRIVATE
    Mira::core Mira::simulator_adapter Mira::state_store kairo::kairo)
target_include_directories(mira_working_context_host_consumer SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_working_context_host_consumer)
mira_enable_sanitizers(mira_working_context_host_consumer)
if(MIRA_BUILD_TESTS)
    add_test(NAME mira_working_context_host_consumer_test
             COMMAND mira_working_context_host_consumer)
    set_tests_properties(mira_working_context_host_consumer_test
                         PROPERTIES LABELS "consumer" TIMEOUT 60)
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_custom_target(docs-check
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_docs.py"
                "${CMAKE_CURRENT_SOURCE_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking Markdown links and fences"
        VERBATIM
    )
    add_custom_target(sbom-check
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_sbom.py"
                "${CMAKE_CURRENT_SOURCE_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking pinned dependencies and SBOM"
        VERBATIM
    )
    add_custom_target(platform-boundary-check
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_platform_boundary.py"
                "${CMAKE_CURRENT_SOURCE_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking Mira Core platform boundary"
        VERBATIM
    )
    add_custom_target(architecture-check
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_architecture.py"
                "${CMAKE_CURRENT_SOURCE_DIR}"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        COMMENT "Checking architecture policy (tools/architecture-policy.json)"
        VERBATIM
    )
endif()

add_custom_target(format-check
    COMMAND "${CMAKE_COMMAND}"
            -DROOT_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckFormat.cmake"
    COMMENT "Checking C++ formatting"
    VERBATIM
)

if(MIRA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

install(TARGETS mira_core mira_state_store mira_workflow mira_memory_host mira_simulator_adapter mira_android_adapter mira_net_transport
    EXPORT MiraTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
# The vendored SQLite archive backs Mira::state_store; exporting it keeps the
# installed package self-contained ($<LINK_ONLY:...> closures resolve within
# the same export set). Threads::Threads from its PRIVATE deps needs the
# find_dependency(Threads) entry in MiraConfig.cmake.in.
install(TARGETS sqlite3
    EXPORT MiraTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
if(TARGET mira_png_adapter)
    install(TARGETS mira_png_adapter EXPORT MiraTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
if(TARGET mira_openssl_transport)
    install(TARGETS mira_openssl_transport
        EXPORT MiraTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
if(TARGET mira_mbedtls_transport)
    install(TARGETS mira_mbedtls_transport
        EXPORT MiraTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT MiraTargets
    FILE MiraTargets.cmake
    NAMESPACE Mira::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Mira
)
configure_package_config_file(
    cmake/MiraConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/MiraConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Mira
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/MiraConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/MiraConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/MiraConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Mira
)
