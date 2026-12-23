# Internal regression fixtures are not dependencies of the installed SDK or examples.
include_directories("${PROJECT_SOURCE_DIR}/src/internal")
add_library(mira_turn_fixture STATIC
    ../src/host/managed_conversation.cpp
    ../src/host/managed_conversation_memory.cpp
    ../src/host/managed_turn_admission.cpp
    ../src/host/managed_conversation_open.cpp
    ../src/host/managed_conversation_commitments.cpp
    ../src/host/managed_conversation_follow_up.cpp
)
target_link_libraries(mira_turn_fixture PUBLIC Mira::memory_host)
mira_enable_warnings(mira_turn_fixture)
mira_enable_sanitizers(mira_turn_fixture)

function(mira_add_test name source label)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${label}" TIMEOUT 90)
endfunction()

mira_add_test(mira_tool_catalog_test m40/tool_catalog_test.cpp "contract;m40")
mira_add_test(mira_mcp_catalog_test m40/mcp_catalog_test.cpp "contract;m40")
mira_add_test(mira_resident_observation_test m39/resident_observation_test.cpp "contract;m39")
mira_add_test(mira_perception_consumer_test m39/perception_consumer_test.cpp "contract;m39")
mira_add_test(mira_perception_history_test m39/perception_history_test.cpp "contract;m39")
mira_add_test(mira_visual_session_test m39/visual_session_test.cpp "contract;m39")
target_link_libraries(mira_visual_session_test PRIVATE Mira::perception_mirador)
mira_add_test(mira_internal_components_test contract/internal_components_test.cpp contract)
target_link_libraries(mira_internal_components_test PRIVATE mira_turn_fixture)
mira_add_test(mira_unit_test unit/baseline_support_test.cpp unit)
mira_add_test(mira_m36_context_admission_test m36/m36_context_admission_test.cpp "contract;m36")
mira_add_test(mira_m36_memory_agent_test m36/m36_memory_agent_test.cpp "contract;m36")
target_link_libraries(mira_m36_context_admission_test PRIVATE Mira::state_store)
target_link_libraries(mira_m36_memory_agent_test PRIVATE Mira::state_store)
mira_add_test(mira_m36_memory_agent_lifecycle_test m36/m36_memory_agent_lifecycle_test.cpp "contract;m36")
mira_add_test(mira_m36_memory_agent_model_test m36/m36_memory_agent_model_test.cpp "contract;m36")
target_link_libraries(mira_m36_memory_agent_lifecycle_test PRIVATE Mira::state_store)
target_link_libraries(mira_m36_memory_agent_model_test PRIVATE Mira::state_store)
mira_add_test(mira_embedding_math_test contract/embedding_math_test.cpp contract)
mira_add_test(mira_task_state_names_test contract/task_state_names_test.cpp contract)
mira_add_test(mira_runtime_lifecycle_test contract/runtime_lifecycle_test.cpp contract)
mira_add_test(mira_context_policy_test contract/context_policy_test.cpp contract)
mira_add_test(mira_public_contract_retention_test contract/public_contract_retention_test.cpp contract)
mira_add_test(mira_verified_fact_test contract/verified_fact_test.cpp contract)
mira_add_test(mira_event_durability_test contract/event_durability_test.cpp contract)
mira_add_test(mira_file_event_time_test contract/file_event_time_test.cpp contract)
if(TARGET mira_png_adapter)
    mira_add_test(mira_png_adapter_test contract/png_adapter_test.cpp contract)
    target_link_libraries(mira_png_adapter_test PRIVATE Mira::png_adapter PNG::PNG)
endif()
mira_add_test(mira_contract_test contract/environment_contract_test.cpp contract)
mira_add_test(mira_text_segmentation_contract_test contract/text_segmentation_contract_test.cpp
    contract)
mira_add_test(mira_executor_integration_test integration/executor_lifecycle_test.cpp integration)
mira_add_test(mira_stress_test stress/runtime_ordering_stress_test.cpp stress)
mira_add_test(mira_m1_core_test m1/m1_core_test.cpp contract)
mira_add_test(mira_m1_action_journal_test m1/m1_action_journal_test.cpp "contract;m1")
add_executable(mira_m1_journal_crash_probe m1/m1_journal_crash_probe.cpp)
target_link_libraries(mira_m1_journal_crash_probe PRIVATE Mira::core)
mira_enable_warnings(mira_m1_journal_crash_probe)
mira_enable_sanitizers(mira_m1_journal_crash_probe)
add_test(NAME mira_m1_journal_crash_matrix
    COMMAND "${CMAKE_COMMAND}" -DPROBE=$<TARGET_FILE:mira_m1_journal_crash_probe>
        -DROOT=${CMAKE_CURRENT_BINARY_DIR}/journal-crash-matrix
        -P "${CMAKE_CURRENT_SOURCE_DIR}/m1/journal_crash_matrix.cmake")
set_tests_properties(mira_m1_journal_crash_matrix PROPERTIES LABELS "contract;m1;replay" TIMEOUT 90)
if(Python3_Interpreter_FOUND)
    add_test(NAME mira_m1_journal_kill_matrix
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m1/journal_kill_matrix.py"
            --probe $<TARGET_FILE:mira_m1_journal_crash_probe>
            --root "${CMAKE_CURRENT_BINARY_DIR}/journal-kill-matrix")
    set_tests_properties(mira_m1_journal_kill_matrix PROPERTIES LABELS "contract;m1;replay" TIMEOUT 120)
else()
    message(FATAL_ERROR "Python3 is required for the external journal kill matrix")
endif()
mira_add_test(mira_m3_action_dispatch_test m3/m3_action_dispatch_test.cpp "contract;m3")
mira_add_test(mira_m2_observation_test m2/m2_observation_coordinate_test.cpp contract)
mira_add_test(mira_m2_simulator_test m2/m2_simulator_scenario_test.cpp contract)
mira_add_test(mira_m2_pipeline_test m2/m2_observation_pipeline_test.cpp contract)

# ---------------------------------------------------------------------------
# M3: model provider and agent loop
# ---------------------------------------------------------------------------

function(mira_add_m3_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::simulator_adapter Mira::net_transport kairo::kairo)
    target_include_directories(${name} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "contract;m3" TIMEOUT 120)
endfunction()

mira_add_m3_test(mira_m3_canonical_test m3/m3_canonical_test.cpp)
mira_add_m3_test(mira_m3_schema_test m3/m3_schema_test.cpp)
mira_add_m3_test(mira_m3_dialect_test m3/m3_dialect_test.cpp)
mira_add_m3_test(mira_m3_extra_body_test m3/m3_extra_body_test.cpp)
mira_add_m3_test(mira_m3_sse_test m3/m3_sse_test.cpp)
mira_add_m3_test(mira_m3_thinking_preview_test m3/m3_thinking_preview_test.cpp)
mira_add_m3_test(mira_m3_anthropic_test m3/m3_anthropic_test.cpp)
mira_add_m3_test(mira_m3_embedding_provider_test m3/m3_embedding_provider_test.cpp)
mira_add_m3_test(mira_m3_reranker_provider_test m3/m3_reranker_provider_test.cpp)
mira_add_m3_test(mira_m3_tool_test m3/m3_tool_test.cpp)
mira_add_m3_test(mira_m3_tool_selection_test m3/m3_tool_selection_test.cpp)
mira_add_m3_test(mira_m3_supervisor_budget_test m3/m3_supervisor_budget_test.cpp)
mira_add_m3_test(mira_m3_transport_test m3/m3_transport_test.cpp)
mira_add_m3_test(mira_m3_connection_policy_test m3/m3_connection_policy_test.cpp)

mira_add_m3_test(mira_m3_private_endpoint_test m3/m3_private_endpoint_test.cpp)
mira_add_m3_test(mira_m3_gateway_test m3/m3_gateway_test.cpp)
mira_add_m3_test(mira_m3_gateway_settlement_test m3/m3_gateway_settlement_test.cpp)
mira_add_m3_test(mira_m3_agent_loop_test m3/m3_agent_loop_test.cpp)
mira_add_m3_test(mira_m3_tool_executor_test m3/m3_tool_executor_test.cpp)
mira_add_m3_test(mira_m3_tool_loop_test m3/m3_tool_loop_test.cpp)
mira_add_m3_test(mira_loop_discovery_test m40/loop_discovery_test.cpp)
set_tests_properties(mira_loop_discovery_test PROPERTIES LABELS "integration;m40")
mira_add_m3_test(mira_m3_continuous_conversation_test m3/m3_continuous_conversation_test.cpp)
mira_add_m3_test(mira_m3_conversation_loop_test m3/m3_conversation_loop_test.cpp)
mira_add_m3_test(mira_m3_assistant_speech_test m3/m3_assistant_speech_test.cpp)
mira_add_m3_test(mira_m3_conversation_system_prompt_test m3/m3_conversation_system_prompt_test.cpp)
mira_add_m3_test(mira_m35_subagent_tools_test m35/m35_subagent_tools_test.cpp)
set_tests_properties(mira_m35_subagent_tools_test PROPERTIES LABELS "contract;m35" TIMEOUT 30)
mira_add_m3_test(mira_m34_subagent_test m34/m34_subagent_test.cpp)
mira_add_m3_test(mira_m34_continuation_test m34/m34_continuation_test.cpp)
mira_add_m3_test(mira_m34_subagent_lifecycle_test m34/m34_subagent_lifecycle_test.cpp)
mira_add_m3_test(mira_m34_subagent_bounds_test m34/m34_subagent_bounds_test.cpp)
set_tests_properties(mira_m34_subagent_test mira_m34_continuation_test mira_m34_subagent_lifecycle_test mira_m34_subagent_bounds_test PROPERTIES LABELS "contract;m34")
mira_add_m3_test(mira_m3_conversation_projection_test m3/m3_conversation_projection_test.cpp)
mira_add_m3_test(mira_m3_conversation_truncation_test m3/m3_conversation_truncation_test.cpp)
mira_add_m3_test(mira_m3_conversation_input_supply_test m3/m3_conversation_input_supply_test.cpp)
mira_add_m3_test(mira_m3_conversation_input_reuse_test m3/m3_conversation_input_reuse_test.cpp)
mira_add_m3_test(mira_m3_conversation_history_transform_test m3/m3_conversation_history_transform_test.cpp)
mira_add_m3_test(mira_m3_replay_test m3/m3_replay_test.cpp)
set_property(TEST mira_m3_replay_test APPEND PROPERTY LABELS replay)
mira_add_m3_test(mira_m3_upload_test m3/m3_upload_test.cpp)
mira_add_test(mira_agent_harness_test integration/agent_harness_test.cpp integration)

if(TARGET mira_openssl_transport)
    mira_add_m3_test(mira_m3_tls_test m3/m3_tls_test.cpp)
    target_link_libraries(mira_m3_tls_test PRIVATE Mira::openssl_transport)
endif()

if(TARGET mira_mbedtls_transport AND OpenSSL_FOUND)
    mira_add_m3_test(mira_m3_mbedtls_test m3/m3_tls_test.cpp)
    target_compile_definitions(mira_m3_mbedtls_test PRIVATE MIRA_TEST_MBEDTLS=1)
    target_link_libraries(mira_m3_mbedtls_test PRIVATE Mira::mbedtls_transport OpenSSL::SSL)
endif()

if(TARGET mira_mbedtls_transport)
    mira_add_m3_test(mira_m3_mbedtls_portable_test m3/m3_mbedtls_portable_test.cpp)
    target_include_directories(mira_m3_mbedtls_portable_test SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/mbedtls/include"
        "${PROJECT_SOURCE_DIR}/third_party/mbedtls/tests/include")
    target_link_libraries(mira_m3_mbedtls_portable_test PRIVATE
        Mira::mbedtls_transport MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)
    if(WIN32)
        set_tests_properties(mira_m3_mbedtls_portable_test PROPERTIES
            ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<TARGET_FILE_DIR:mira_mbedtls_transport>")
    endif()
    if(MIRA_ENABLE_TSAN)
        # The portable fixture runs a Mbed TLS server and client in one process.
        # Their shared upstream PSA global state is not a Mira concurrency path;
        # TSAN still covers the client adapter against the OpenSSL server fixture.
        set_tests_properties(mira_m3_mbedtls_portable_test PROPERTIES DISABLED TRUE)
    endif()
endif()

if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
    if(TARGET mira_mcp_digest)
        add_test(NAME mira_mcp_digest_test
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m40/mcp_digest_test.py"
                    "$<TARGET_FILE:mira_mcp_digest>")
        set_tests_properties(mira_mcp_digest_test PROPERTIES LABELS "contract;m40" TIMEOUT 30)
    endif()
    if(MIRA_HAS_MCP_STDIO)
        add_executable(mira_mcp_stdio_probe m40/mcp_stdio_test.cpp)
        target_link_libraries(mira_mcp_stdio_probe PRIVATE Mira::net_transport kairo::kairo)
        target_include_directories(mira_mcp_stdio_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_include_directories(mira_mcp_stdio_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
        mira_enable_warnings(mira_mcp_stdio_probe)
        mira_enable_sanitizers(mira_mcp_stdio_probe)
        add_test(NAME mira_mcp_stdio_process_test COMMAND mira_mcp_stdio_probe
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m40/mcp_stdio_server.py")
        set_tests_properties(mira_mcp_stdio_process_test PROPERTIES LABELS "contract;m40"
            ENVIRONMENT "MCP_SECRET=PRIVATE" TIMEOUT 30)
    endif()
    add_executable(mira_mcp_http_probe m40/mcp_http_test.cpp)
    target_link_libraries(mira_mcp_http_probe PRIVATE Mira::net_transport kairo::kairo)
    target_include_directories(mira_mcp_http_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(mira_mcp_http_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(mira_mcp_http_probe)
    mira_enable_sanitizers(mira_mcp_http_probe)
    add_test(NAME mira_mcp_http_process_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m40/mcp_http_process_test.py"
                "$<TARGET_FILE:mira_mcp_http_probe>")
    set_tests_properties(mira_mcp_http_process_test PROPERTIES LABELS "contract;m40" TIMEOUT 60)
endif()

if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
    if(TARGET mira_memory_chat)
        add_test(NAME mira_host_entry_test
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/contract/host_entry_test.py"
                    "$<TARGET_FILE:mira_memory_chat>")
        set_tests_properties(mira_host_entry_test PROPERTIES LABELS "consumer;m44;m46" TIMEOUT 40)
    endif()
    add_executable(mira_chat_fixture m37/chat_fixture.cpp)
    target_link_libraries(mira_chat_fixture PRIVATE mira_turn_fixture Mira::simulator_adapter
        Mira::net_transport kairo::kairo)
    mira_enable_warnings(mira_chat_fixture)
    mira_enable_sanitizers(mira_chat_fixture)
    add_test(NAME mira_memory_chat_process_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m30/memory_chat_process_test.py"
                "$<TARGET_FILE:mira_chat_fixture>")
    # The CLI fixture launches dozens of processes and drains multiple scheduled
    # scans. Allow for instrumented startup and Windows process creation costs.
    set_tests_properties(mira_memory_chat_process_test PROPERTIES LABELS "integration;m30" TIMEOUT 90)
    if(MIRA_ENABLE_TSAN OR WIN32)
        set_tests_properties(mira_memory_chat_process_test PROPERTIES TIMEOUT 180)
    endif()
    add_test(NAME mira_managed_conversation_process_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m37/managed_conversation_process_test.py"
                "$<TARGET_FILE:mira_chat_fixture>")
    set_tests_properties(mira_managed_conversation_process_test PROPERTIES LABELS "integration;m37" TIMEOUT 60)
endif()

if(TARGET mira_mbedtls_transport)
    add_executable(mira_m3_interop_probe m3/m3_interop_probe.cpp)
    target_link_libraries(mira_m3_interop_probe PRIVATE
        Mira::core Mira::net_transport Mira::mbedtls_transport kairo::kairo)
    target_include_directories(mira_m3_interop_probe PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(mira_m3_interop_probe SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(mira_m3_interop_probe)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(mira_m3_interop_probe PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(mira_m3_interop_probe)
endif()

# ---------------------------------------------------------------------------
# M4: context, memory and recovery foundations
# ---------------------------------------------------------------------------

function(mira_add_m4_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "contract;m4" TIMEOUT 120)
endfunction()

mira_add_m4_test(mira_m4_contracts_test m4/m4_contracts_test.cpp)
mira_add_m4_test(mira_m4_context_manager_test m4/m4_context_manager_test.cpp)
mira_add_m4_test(mira_m4_checkpoint_test m4/m4_checkpoint_test.cpp)
mira_add_m4_test(mira_m4_recovery_test m4/m4_recovery_test.cpp)

# Durable SQLite/WAL reference backends need mira_state_store.
function(mira_add_m4_store_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::state_store kairo::kairo Mira::sqlite3)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "contract;m4" TIMEOUT 300)
endfunction()

mira_add_m4_store_test(mira_m4_sqlite_checkpoint_test m4/m4_sqlite_checkpoint_test.cpp)
mira_add_m4_store_test(mira_m4_sqlite_memory_test m4/m4_sqlite_memory_test.cpp)
mira_add_m4_store_test(mira_m31_memory_capacity_test m31/sqlite_memory_capacity_test.cpp)
mira_add_m4_store_test(mira_m4_store_open_test m4/m4_store_open_test.cpp)
mira_add_m4_store_test(mira_m4_memory_retrieval_test m4/m4_memory_retrieval_test.cpp)
mira_add_m4_store_test(mira_m4_memory_scope_budget_test m4/m4_memory_scope_budget_test.cpp)
mira_add_m4_store_test(mira_m4_consolidation_test m4/m4_consolidation_test.cpp)
mira_add_m4_store_test(mira_m4_extraction_supply_test m4/m4_extraction_supply_test.cpp)
mira_add_m4_store_test(mira_m4_write_evolution_test m4/m4_write_evolution_test.cpp)
mira_add_m4_store_test(mira_m4_stateful_replay_test m4/m4_stateful_replay_test.cpp)
add_executable(mira_m4_restart_probe m4/m4_restart_probe.cpp)
target_link_libraries(mira_m4_restart_probe PRIVATE Mira::state_store kairo::kairo)
mira_enable_warnings(mira_m4_restart_probe)
mira_enable_sanitizers(mira_m4_restart_probe)
add_test(NAME mira_m4_restart_test COMMAND "${CMAKE_COMMAND}"
    -DPROBE=$<TARGET_FILE:mira_m4_restart_probe>
    -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}
    -P "${CMAKE_CURRENT_SOURCE_DIR}/m4/m4_restart.cmake")
set_tests_properties(mira_m4_restart_test PROPERTIES LABELS "integration;m4" TIMEOUT 300)
mira_add_m4_store_test(mira_m4_fusion_eval_test m4/m4_fusion_eval.cpp)
mira_add_m4_store_test(mira_m4_memory_embedding_test m4/m4_memory_embedding_test.cpp)
mira_add_m4_store_test(mira_m4_hybrid_wiring_test m4/m4_hybrid_wiring_test.cpp)
mira_add_m4_store_test(mira_m4_claim_key_test m4/m4_claim_key_test.cpp)
mira_add_m4_store_test(mira_m4_memory_lexical_test m4/m4_memory_lexical_test.cpp)
mira_add_m4_store_test(mira_m4_lexical_eval_test m4/m4_lexical_eval.cpp)
target_compile_definitions(mira_m4_lexical_eval_test PRIVATE
    "MIRA_LEXICAL_EVAL_DATASET=\"${PROJECT_SOURCE_DIR}/tests/benchmark/hybrid-retrieval/eval_dataset.json\"")
mira_add_m4_store_test(mira_m4_retention_sweep_test m4/m4_retention_sweep_test.cpp)
mira_add_m4_test(mira_m4_continuation_test m4/m4_continuation_test.cpp)
mira_add_m4_test(mira_m4_supervisor_test m4/m4_supervisor_test.cpp)

# ---------------------------------------------------------------------------
# M8: workflow dual-path contracts (pure functions; no Executor routing)
# ---------------------------------------------------------------------------

function(mira_add_m8_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    mira_enable_warnings(${name})
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "contract;m8" TIMEOUT 90)
endfunction()

mira_add_m8_test(mira_workflow_decode_test contract/workflow_decode_test.cpp)
mira_add_m8_test(mira_workflow_event_encoding_test contract/workflow_event_encoding_test.cpp)
mira_add_m8_test(mira_m8_ir_test m8/m8_ir_test.cpp)
mira_add_m8_test(mira_m8_run_test m8/m8_run_test.cpp)
mira_add_m8_test(mira_m8_versioning_test m8/m8_versioning_test.cpp)
mira_add_m8_test(mira_m8_events_test m8/m8_events_test.cpp)
mira_add_m8_test(mira_m8_tools_test m8/m8_tools_test.cpp)

# ---------------------------------------------------------------------------
# M9: workflow runtime minimal loop (stage B; Executor-routed execution)
# ---------------------------------------------------------------------------

function(mira_add_m9_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m9" TIMEOUT 120)
endfunction()

mira_add_m9_test(mira_m9_execution_test m9/m9_execution_test.cpp)
mira_add_m9_test(mira_m9_control_test m9/m9_control_test.cpp)
mira_add_m9_test(mira_workflow_catalog_test m40/workflow_catalog_test.cpp)
set_tests_properties(mira_workflow_catalog_test PROPERTIES LABELS "integration;m40")
mira_add_m9_test(mira_m9_tools_test m9/m9_tools_test.cpp)

# M4-17: long-task and memory benchmark harness. Asserts fidelity invariants;
# writes a JSON manifest for docs/benchmarks/long-task-memory.md.
add_executable(mira_m4_stateful_benchmark benchmark/m4_stateful_benchmark.cpp)
target_link_libraries(mira_m4_stateful_benchmark PRIVATE
    Mira::core Mira::state_store kairo::kairo)
target_include_directories(mira_m4_stateful_benchmark PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(mira_m4_stateful_benchmark SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_m4_stateful_benchmark)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_options(mira_m4_stateful_benchmark PRIVATE -Wno-deprecated-declarations)
endif()
mira_enable_sanitizers(mira_m4_stateful_benchmark)
add_test(NAME mira_m4_stateful_benchmark COMMAND mira_m4_stateful_benchmark)
set_tests_properties(mira_m4_stateful_benchmark PROPERTIES LABELS "benchmark;m4" TIMEOUT 900)

add_test(
    NAME mira_public_headers_test
    COMMAND "${CMAKE_COMMAND}"
            -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DBINARY_DIR=${PROJECT_BINARY_DIR}/header-check
            -DGENERATOR=${CMAKE_GENERATOR}
            -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunHeaderCheck.cmake
)
set_tests_properties(mira_public_headers_test PROPERTIES LABELS "contract;headers" TIMEOUT 90)

add_test(
    NAME mira_installed_consumer_test
    COMMAND "${CMAKE_COMMAND}"
            -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
            -DBINARY_DIR=${PROJECT_BINARY_DIR}/consumer-check
            -DPROJECT_BUILD_DIR=${PROJECT_BINARY_DIR}
            -DGENERATOR=${CMAKE_GENERATOR}
            -DCXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DEXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}
            -DBUILD_CONFIG=$<CONFIG>
            -DMIRA_ENABLE_ASAN=${MIRA_ENABLE_ASAN}
            -DMIRA_ENABLE_UBSAN=${MIRA_ENABLE_UBSAN}
            -DMIRA_ENABLE_TSAN=${MIRA_ENABLE_TSAN}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunInstalledConsumer.cmake
)
set_tests_properties(mira_installed_consumer_test PROPERTIES LABELS "contract;consumer" TIMEOUT 180)

if(Python3_Interpreter_FOUND)
    add_test(NAME mira_architecture_paths_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/architecture_paths_test.py")
    set_tests_properties(mira_architecture_paths_test PROPERTIES LABELS "contract;architecture")
    add_test(NAME mira_docs_test
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_docs.py"
                "${PROJECT_SOURCE_DIR}")
    set_tests_properties(mira_docs_test PROPERTIES LABELS "docs")
    add_test(NAME mira_sbom_test
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_sbom.py"
                "${PROJECT_SOURCE_DIR}")
    set_tests_properties(mira_sbom_test PROPERTIES LABELS "supply-chain")
    add_test(NAME mira_platform_boundary_test
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/check_platform_boundary.py"
                "${PROJECT_SOURCE_DIR}")
    set_tests_properties(mira_platform_boundary_test PROPERTIES LABELS "contract;platform")
endif()

# ---------------------------------------------------------------------------
# M10: workflow intervention and the full policy set (stage C)
# ---------------------------------------------------------------------------

function(mira_add_m10_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m10" TIMEOUT 120)
endfunction()

mira_add_m10_test(mira_m10_policy_test m10/m10_policy_test.cpp)
mira_add_m10_test(mira_m10_patch_test m10/m10_patch_test.cpp)
mira_add_m10_test(mira_m10_interaction_test m10/m10_interaction_test.cpp)

# ---------------------------------------------------------------------------
# M11: trajectory compilation, task induction and the publish gate (stage D)
# ---------------------------------------------------------------------------

function(mira_add_m11_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m11" TIMEOUT 120)
endfunction()

mira_add_m11_test(mira_m11_compile_test m11/m11_compile_test.cpp)
mira_add_m11_test(mira_m11_publish_test m11/m11_publish_test.cpp)
mira_add_m11_test(mira_m11_induction_test m11/m11_induction_test.cpp)

# ---------------------------------------------------------------------------
# M12: stage E - App Model and navigation
# ---------------------------------------------------------------------------

function(mira_add_m12_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m12" TIMEOUT 120)
endfunction()

mira_add_m12_test(mira_m12_contract_test m12/m12_contract_test.cpp)
mira_add_m12_test(mira_m12_navigation_test m12/m12_navigation_test.cpp)
mira_add_m12_test(mira_m12_events_test m12/m12_events_test.cpp)

# ---------------------------------------------------------------------------
# M13: stage F - memory domains and the learning loop
# ---------------------------------------------------------------------------

function(mira_add_m13_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m13" TIMEOUT 120)
endfunction()

mira_add_m13_test(mira_m13_contract_test m13/m13_contract_test.cpp)
mira_add_m13_test(mira_m13_learning_test m13/m13_learning_test.cpp)
mira_add_m13_test(mira_m13_events_test m13/m13_events_test.cpp)

# MNT-202609-25: learning persistence against the real SQLite backend and the
# DEC-030 §5 event-rebuild recipe need Mira::state_store as well.
function(mira_add_m13_persistence_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter Mira::state_store
        kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m13" TIMEOUT 300)
endfunction()

mira_add_m13_persistence_test(mira_m13_learning_persistence_test
    m13/m13_learning_persistence_test.cpp)
target_link_libraries(mira_m13_learning_persistence_test PRIVATE Mira::sqlite3)

mira_add_m13_persistence_test(mira_workflow_catalog_learning_test
    m40/workflow_catalog_learning_test.cpp)
set_property(TEST mira_workflow_catalog_learning_test APPEND PROPERTY LABELS m40)

# M14 (DEC-031): the recovery orchestrator lives in Mira::workflow; its tests
# also assemble a ModelGateway over a scripted provider.
function(mira_add_m14_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m14" TIMEOUT 180)
endfunction()

mira_add_m14_test(mira_m14_recovery_test m14/m14_recovery_test.cpp)

# M15 (MNT-202609-29, DEC-034): the minimal eval profile harness. The
# recorded round doubles as a regression gate: any G1-G6 or budget failure
# exits non-zero. Links the state store for the D-arm SQLite learning
# context (same shape as the M13 persistence test).
function(mira_add_m15_eval name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter Mira::state_store
        kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m15" TIMEOUT 900)
endfunction()

mira_add_m15_eval(mira_m15_eval_profile_harness m15/m15_eval_profile_harness.cpp)
mira_add_test(mira_m15_event_normalization_test m15/m15_event_normalization_test.cpp "contract;m15")

# M16 (DEC-032 Stage A): the long-session Layer 0 baseline harness. A pure
# deterministic single-threaded driver over StandardContextManager; any
# pre-frozen G1-G6 gate failure exits non-zero so CI treats the baseline as
# a regression gate. No model, no async work, no executor tasks.
function(mira_add_m16_baseline name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m16" TIMEOUT 600)
endfunction()

mira_add_m16_baseline(mira_m16_long_session_baseline m16/m16_long_session_baseline.cpp)

# M17 (DEC-032 Stage B): Layer 1 retrieval contracts and the in-memory
# reference index; the contract suite also exercises the supervisor routing
# (shutdown rejection) so it links the executor. The eval harness runs the
# frozen retrieval dataset with R1-R4 gates and exits non-zero on failure.
function(mira_add_m17_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m17" TIMEOUT 120)
endfunction()

mira_add_m17_test(mira_m17_context_retrieval_test m17/m17_context_retrieval_test.cpp)
mira_add_m17_test(mira_m17_retrieval_eval m17/m17_retrieval_eval.cpp)
mira_add_m17_test(mira_m17_lexical_cjk_test m17/m17_lexical_cjk_test.cpp)

# M18 (DEC-032 Stage C): Layer 2 rerank contract and the deterministic
# reference reranker; the contract suite also exercises the supervisor routing
# (shutdown rejection). The eval harness re-runs the frozen M17 dataset and
# gates the B-vs-C comparison (C1-C4), exiting non-zero on failure.
function(mira_add_m18_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m18" TIMEOUT 120)
endfunction()

mira_add_m18_test(mira_m18_context_rerank_test m18/m18_context_rerank_test.cpp)
mira_add_m18_test(mira_m18_rerank_eval m18/m18_rerank_eval.cpp)
mira_add_m18_test(mira_m18_rerank_cjk_test m18/m18_rerank_cjk_test.cpp)


# M19 (DEC-032 Stage D): Layer 3 semantic consolidation — checkpoint
# contracts, the model-backed reference consolidator, the commit pipeline
# (five-tuple validation, terminal idempotency) and the supervisor Deferrable
# routing. The eval harness runs the frozen consolidation dataset with gates
# D1-D5 and exits non-zero on failure.
function(mira_add_m19_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m19" TIMEOUT 120)
endfunction()

mira_add_m19_test(mira_m19_context_consolidation_test m19/m19_context_consolidation_test.cpp)
mira_add_m19_test(mira_m19_consolidation_eval m19/m19_consolidation_eval.cpp)

# M20 (DEC-035 Stage W1): WorkingContextSnapshot — deterministic projection
# from committed checkpoints, the monotonic commit pipeline (five-tuple
# validation, terminal idempotency, same-watermark conflict fail-closed) and
# the supervisor Deferrable routing. The eval harness runs the frozen
# checkpoint-chain dataset with gates W1-G1..G6 and exits non-zero on failure.
function(mira_add_m20_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m20" TIMEOUT 120)
endfunction()

mira_add_m20_test(mira_m20_working_context_test m20/m20_working_context_test.cpp)
mira_add_m20_test(mira_m20_working_context_eval m20/m20_working_context_eval.cpp)

# M21 (DEC-035 Stage W2): the model-mediated IContextCurator — previous
# snapshot + checkpoint + recent events curation with provenance binding and
# the degenerate-merge guard, the schema 1.1 snapshot extension (five
# Curator sections, generated_by) and the supervisor Deferrable routing. The
# eval harness runs the frozen curation dataset with gates W2-G1..G6 and
# exits non-zero on failure.
function(mira_add_m21_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m21" TIMEOUT 120)
endfunction()

mira_add_m21_test(mira_m21_context_curator_test m21/m21_context_curator_test.cpp)
mira_add_m21_test(mira_m21_curator_eval m21/m21_curator_eval.cpp)

# M22 (DEC-035 Stage W3): the supervisor-driven automatic Working Context
# refresh — trigger policy (watermark / event-count axes), per-session-chain
# coalescing, the task-boundary forced flush and the failure fallback, all
# routed through the existing supervisor Deferrable curation route. The eval
# harness runs the frozen auto-trigger dataset with gates W3-G1..G6 and exits
# non-zero on failure.
function(mira_add_m22_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m22" TIMEOUT 120)
endfunction()

mira_add_m22_test(mira_m22_auto_trigger_test m22/m22_auto_trigger_test.cpp)
mira_add_m22_test(mira_m22_auto_trigger_eval m22/m22_auto_trigger_eval.cpp)

# ---------------------------------------------------------------------------
# M23 (DEC-035 Stage W4): the single Working Context -> Memory promotion
# bridge — deterministic candidate projection from committed snapshots
# (frozen section -> kind mapping, drop counters, deterministic record ids)
# routed through the existing MemoryConsolidator policy pipeline via the new
# consolidate_candidates entry (duplicate-noop tightening, approval gate,
# supersede), the read-only snapshot-store boundary and the generic
# supervisor Deferrable routing. Gates W4-G1..G6 live in the contract suite.
# ---------------------------------------------------------------------------

function(mira_add_m23_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m23" TIMEOUT 120)
endfunction()

mira_add_m23_test(mira_m23_promotion_test m23/m23_promotion_test.cpp)

# ---------------------------------------------------------------------------
# M24 (DEC-035 Stage W5): the subagent Working Context fork/merge bridge —
# snapshot fork over the committed parent baseline (schema 1.2 additive fork
# provenance), the mechanical local-delta projection (inherited skip,
# lineage-bound supersede, addition) and the deterministic parent merge
# policy over the existing §5.2 commit pipeline. The eval harness runs the
# frozen fork/merge chain dataset with gate W5-G6 and exits non-zero on
# failure.
# ---------------------------------------------------------------------------

function(mira_add_m24_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core Mira::workflow kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m24" TIMEOUT 120)
endfunction()

mira_add_m24_test(mira_m24_fork_merge_test m24/m24_fork_merge_test.cpp)
# The test suite is split by responsibility across two translation units
# (architecture max-file-lines budget); both link into the single target and
# the case table in m24_fork_merge_test.cpp drives all 22 cases.
target_sources(mira_m24_fork_merge_test PRIVATE m24/m24_fork_merge_lifecycle.cpp)
mira_add_m24_test(mira_m24_fork_merge_eval m24/m24_fork_merge_eval.cpp)

# ---------------------------------------------------------------------------
# M25 (DEC-045): the host-integration round - the AgentLoop Working Context
# snapshot supply seam (zero-drift injection, identity gate, bounded
# rendering, degradation) and the explicit host orchestration of the W3/W4/W5
# surfaces over the existing pipelines. Gates HI-G1..G4 live in the
# tests/m25/ contract/lifecycle matrix (IVA-owned), HI-G5 in
# tests/integration/working_context_host_test.cpp. The former standalone
# consumer (HI-G6) was retired in M44-03. The compile
# definition below anchors the symbol-level zero-automation scan at the
# product sources.
# ---------------------------------------------------------------------------

function(mira_add_m25_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    target_compile_definitions(${name} PRIVATE M25_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m25" TIMEOUT 120)
endfunction()

mira_add_m25_test(mira_m25_loop_seam_test m25/m25_loop_seam_test.cpp)
mira_add_m25_test(mira_m25_host_orchestration_test m25/m25_host_orchestration_test.cpp)

# ---------------------------------------------------------------------------
# M27 (DEC-041 first stage): the session World State projection core - the
# entity-vocabulary catalog consistency and fail-closed matrix (WS-G1), the
# purity/operator/capacity/fail-closed matrix (WS-G2/G4/G5) and the
# rebuild/wire/error-domain matrix (WS-G3/G6) over the milestone §4 frozen
# contract. IVA-owned; split by the architecture max-file-lines budget along
# the M24/M26 precedent. Labels integration;m27, TIMEOUT 120. The vocabulary
# target additionally links Mira::workflow to drive the authoritative
# parse_tool_reference (tests requires already include workflow); the
# M27_SOURCE_DIR definition anchors the header face scans.
# ---------------------------------------------------------------------------

function(mira_add_m27_test name source)
    cmake_parse_arguments(M27_ARG "" "" "EXTRA_LIBS" ${ARGN})
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core kairo::kairo ${M27_ARG_EXTRA_LIBS})
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    target_compile_definitions(${name} PRIVATE M27_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m27" TIMEOUT 120)
endfunction()

mira_add_m27_test(mira_m27_entity_vocabulary_test m27/m27_entity_vocabulary_test.cpp
    EXTRA_LIBS Mira::workflow)
mira_add_m27_test(mira_m27_world_state_test m27/m27_world_state_test.cpp)
# The gate matrix is split by responsibility across two translation units;
# both link into the single target and the case table in
# m27_world_state_test.cpp drives all cases.
target_sources(mira_m27_world_state_test PRIVATE m27/m27_wire_rebuild.cpp)

mira_add_test(mira_working_context_host_test integration/working_context_host_test.cpp
    integration)

# ---------------------------------------------------------------------------
# M28 (DEC-068): the interaction coordinator - the principal-level input
# entry point. The gate matrix M28-G1..M28-G6 (admission and stage
# separation, idempotency, routing, result association, context ownership and
# Executor discipline) over the milestone §4 frozen contract. Labels
# integration;m28, TIMEOUT 120.
# ---------------------------------------------------------------------------

function(mira_add_m28_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE Mira::core kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m28" TIMEOUT 120)
endfunction()

mira_add_m28_test(mira_m28_input_admission_test m28/m28_input_admission_test.cpp)
mira_add_m28_test(mira_m28_input_ledger_test m28/m28_input_ledger_test.cpp)
mira_add_m28_test(mira_m28_routing_test m28/m28_routing_test.cpp)
mira_add_m28_test(mira_m28_result_association_test m28/m28_result_association_test.cpp)
mira_add_m28_test(mira_m28_context_ownership_test m28/m28_context_ownership_test.cpp)
mira_add_m28_test(mira_m28_lifecycle_test m28/m28_lifecycle_test.cpp)
mira_add_m28_test(mira_managed_turn_admission_test m40/managed_turn_admission_test.cpp)
target_link_libraries(mira_managed_turn_admission_test PRIVATE mira_turn_fixture)
set_tests_properties(mira_managed_turn_admission_test PROPERTIES LABELS "integration;m40" TIMEOUT 30)
mira_add_m28_test(mira_managed_tools_test m40/managed_tools_test.cpp)
target_link_libraries(mira_managed_tools_test PRIVATE mira_turn_fixture Mira::net_transport)
if(TARGET mira_openssl_transport)
    target_link_libraries(mira_managed_tools_test PRIVATE Mira::openssl_transport)
    if(OPENSSL_VERSION VERSION_GREATER_EQUAL "1.1.1")
        mira_add_test(mira_openssl_module_verifier_test m40/openssl_module_verifier_test.cpp "contract;m40")
        target_link_libraries(mira_openssl_module_verifier_test PRIVATE Mira::openssl_transport)
    endif()
endif()
if(Python3_Interpreter_FOUND AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME mira_managed_mcp_http_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m40/mcp_http_process_test.py"
                "$<TARGET_FILE:mira_managed_tools_test>" managed)
    set_tests_properties(mira_managed_mcp_http_test PROPERTIES LABELS "integration;m40" TIMEOUT 60)
endif()
set_tests_properties(mira_managed_tools_test PROPERTIES LABELS "integration;m40")
mira_add_m28_test(mira_managed_conversation_test m37/managed_conversation_test.cpp)
target_link_libraries(mira_managed_conversation_test PRIVATE mira_turn_fixture)
set_tests_properties(mira_managed_conversation_test PROPERTIES LABELS "integration;m37")

# M29 / DEC-102: deterministic ownership, durable transitions, reliable
# delivery and user correction at model/action boundaries.
function(mira_add_m29_test name source)
    mira_add_m28_test(${name} ${source})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m29" TIMEOUT 120)
endfunction()
mira_add_m29_test(mira_m29_arbitration_test m29/m29_arbitration_test.cpp)
mira_add_m29_test(mira_m29_ledger_atomicity_test m29/m29_ledger_atomicity_test.cpp)
mira_add_m29_test(mira_m29_delivery_test m29/m29_delivery_test.cpp)
mira_add_m29_test(mira_m29_lifecycle_test m29/m29_lifecycle_test.cpp)
mira_add_m29_test(mira_m29_loop_interruption_test m29/m29_loop_interruption_test.cpp)
mira_add_m29_test(mira_m29_clarification_recovery_test m29/m29_clarification_recovery_test.cpp)
mira_add_m29_test(mira_m29_restart_replay_test m29/m29_restart_replay_test.cpp)
mira_add_m29_test(mira_m29_recovery_verification_test m29/m29_recovery_verification_test.cpp)
mira_add_m29_test(mira_m29_recovery_faults_test m29/m29_recovery_faults_test.cpp)
mira_add_m29_test(mira_m29_recovery_lifecycle_test m29/m29_recovery_lifecycle_test.cpp)
function(mira_add_m45_test name source)
    mira_add_m28_test(${name} ${source})
    set_tests_properties(${name} PROPERTIES LABELS "integration;m45" TIMEOUT 120)
endfunction()
mira_add_m45_test(mira_m45_reliability_test m45/m45_reliability_test.cpp)
mira_add_m45_test(mira_m45_runtime_convergence_test m45/m45_runtime_convergence_test.cpp)
target_link_libraries(mira_m45_runtime_convergence_test PRIVATE Mira::simulator_adapter)

# M46-04: internal conversation loop with controlled platform operations.
mira_add_test(mira_m46_basic_tools_test m46/m46_basic_tools_test.cpp "integration;m46")

# M46-04: public service only, no TurnEngine fixture.
mira_add_test(mira_m46_public_intake_test m46/m46_public_intake_test.cpp "integration;m46")
target_link_libraries(mira_m46_public_intake_test PRIVATE Mira::memory_host)
mira_add_test(mira_m46_public_work_test m46/m46_public_work_test.cpp "integration;m46")
target_link_libraries(mira_m46_public_work_test PRIVATE Mira::memory_host)
mira_add_test(mira_m46_public_relations_test m46/m46_public_relations_test.cpp "integration;m46")
target_link_libraries(mira_m46_public_relations_test PRIVATE Mira::memory_host)
mira_add_test(mira_m46_public_delivery_test m46/m46_public_delivery_test.cpp "integration;m46")
target_link_libraries(mira_m46_public_delivery_test PRIVATE Mira::memory_host)
mira_add_test(mira_m46_public_files_test m46/m46_public_files_test.cpp "integration;m46")
target_link_libraries(mira_m46_public_files_test PRIVATE Mira::memory_host)
if(Python3_Interpreter_FOUND)
    add_test(NAME mira_m46_work_crash_test
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m46/work_crash_test.py"
            $<TARGET_FILE:mira_m46_public_work_test> $<TARGET_FILE:mira_m46_public_files_test>
            $<TARGET_FILE:mira_m46_public_relations_test> $<TARGET_FILE:mira_m46_public_delivery_test>)
    set_tests_properties(mira_m46_work_crash_test PROPERTIES LABELS "integration;m46" TIMEOUT 40)
endif()

# M46-02: internal TurnEngine fixture, not the public persistent intake service.
mira_add_m28_test(mira_m46_restricted_conversation_test m46/m46_restricted_conversation_test.cpp)
target_link_libraries(mira_m46_restricted_conversation_test PRIVATE mira_turn_fixture)
set_tests_properties(mira_m46_restricted_conversation_test PROPERTIES LABELS "integration;m46" TIMEOUT 120)

mira_add_test(mira_m47_task_effect_test m47/m47_task_effect_test.cpp "integration;m47")
target_link_libraries(mira_m47_task_effect_test PRIVATE mira_turn_fixture)
target_include_directories(mira_m47_task_effect_test PRIVATE "${PROJECT_SOURCE_DIR}/src/host")

# M30 / DEC-107: principal scopes and automatic interaction memory work.
foreach(mira_m30_case scope_binding lifecycle recording lifecycle_faults recall_groups event_slices conversation_index conversation_index_lexical social_directory social_profile social_relationship social_erasure_recovery social_inference
                     preference_approval preference_intent preference_change preference_model preference_quote preference_security preference_recovery preference_lifecycle record_erasure scope_forget world_fact goal_store goal_occurrence_store goal_dispatch_poller goal_fulfillment recurring_commitment)
    mira_add_test(mira_m30_${mira_m30_case}_test m30/m30_${mira_m30_case}_test.cpp "contract;m30")
    target_link_libraries(mira_m30_${mira_m30_case}_test PRIVATE Mira::state_store)
endforeach()
mira_add_test(mira_m30_coordinated_goal_dispatch_test m30/m30_coordinated_goal_dispatch_test.cpp "contract;m30")
target_link_libraries(mira_m30_coordinated_goal_dispatch_test PRIVATE Mira::state_store Mira::simulator_adapter)
add_executable(mira_m30_coordinated_goal_crash_probe m30/m30_coordinated_goal_crash_probe.cpp)
target_link_libraries(mira_m30_coordinated_goal_crash_probe PRIVATE Mira::core Mira::state_store Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_m30_coordinated_goal_crash_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(mira_m30_coordinated_goal_crash_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_m30_coordinated_goal_crash_probe)
mira_enable_sanitizers(mira_m30_coordinated_goal_crash_probe)
add_test(NAME mira_m30_coordinated_goal_kill_matrix
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m1/journal_kill_matrix.py"
        --probe $<TARGET_FILE:mira_m30_coordinated_goal_crash_probe>
        --root "${CMAKE_CURRENT_BINARY_DIR}/coordinated-goal-kill-matrix"
        --stages before-result after-result after-action-start uncertain-action automatic-recovery
            continuation-redelivery continuation-with-history initial-redelivery recurring-redelivery
            recurring-uncertain-action recurring-automatic-recovery recurring-after-result
        --reopen-stages after-action-start uncertain-action recurring-after-result
        --second-kill-stages continuation-redelivery continuation-with-history initial-redelivery
            recurring-redelivery recurring-uncertain-action)
set_tests_properties(mira_m30_coordinated_goal_kill_matrix PROPERTIES LABELS "contract;m30;replay" TIMEOUT 90)
target_link_libraries(mira_m30_social_relationship_test PRIVATE Mira::sqlite3)
target_link_libraries(mira_m30_conversation_index_lexical_test PRIVATE Mira::sqlite3)
target_link_libraries(mira_m30_social_erasure_recovery_test PRIVATE Mira::sqlite3)
target_link_libraries(mira_m30_goal_store_test PRIVATE Mira::sqlite3)
target_link_libraries(mira_m30_goal_occurrence_store_test PRIVATE Mira::sqlite3)
target_link_libraries(mira_m30_record_erasure_test PRIVATE Mira::sqlite3)
mira_add_test(mira_m30_recording_batch_test m30/m30_recording_batch_test.cpp "contract;m30")
target_link_libraries(mira_m30_recording_batch_test PRIVATE Mira::workflow Mira::state_store)
add_executable(mira_m30_settled_memory_crash_probe m30/m30_settled_memory_crash_probe.cpp)
target_link_libraries(mira_m30_settled_memory_crash_probe PRIVATE Mira::core Mira::state_store Mira::simulator_adapter kairo::kairo)
target_include_directories(mira_m30_settled_memory_crash_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(mira_m30_settled_memory_crash_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_m30_settled_memory_crash_probe)
mira_enable_sanitizers(mira_m30_settled_memory_crash_probe)
add_test(NAME mira_m30_settled_memory_kill_matrix
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m1/journal_kill_matrix.py"
        --probe $<TARGET_FILE:mira_m30_settled_memory_crash_probe>
        --root "${CMAKE_CURRENT_BINARY_DIR}/settled-memory-kill-matrix"
        --stages before-host-settlement before-failed-settlement undelivered-completion
                 before-settlement-ledger before-receipt after-receipt after-erasure)
set_tests_properties(mira_m30_settled_memory_kill_matrix PROPERTIES LABELS "contract;m30;replay" TIMEOUT 90)
target_link_libraries(mira_m30_world_fact_test PRIVATE Mira::workflow Mira::sqlite3)
mira_add_test(mira_m30_skill_hint_source_test m30/m30_skill_hint_source_test.cpp "contract;m30;replay")
target_link_libraries(mira_m30_skill_hint_source_test PRIVATE Mira::workflow Mira::state_store)
add_executable(mira_m30_world_memory_crash_probe m30/m30_world_memory_crash_probe.cpp)
target_link_libraries(mira_m30_world_memory_crash_probe PRIVATE Mira::core Mira::state_store kairo::kairo)
target_include_directories(mira_m30_world_memory_crash_probe PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(mira_m30_world_memory_crash_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
mira_enable_warnings(mira_m30_world_memory_crash_probe)
mira_enable_sanitizers(mira_m30_world_memory_crash_probe)
add_test(NAME mira_m30_world_memory_kill_matrix
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/m1/journal_kill_matrix.py"
        --probe $<TARGET_FILE:mira_m30_world_memory_crash_probe>
        --root "${CMAKE_CURRENT_BINARY_DIR}/world-memory-kill-matrix"
        --stages middle-of-page before-cursor after-cursor after-erasure discover-sessions)
set_tests_properties(mira_m30_world_memory_kill_matrix PROPERTIES LABELS "contract;m30;replay" TIMEOUT 90)
mira_add_test(mira_m30_navigation_world_test m30/m30_navigation_world_test.cpp "contract;m30")
target_link_libraries(mira_m30_navigation_world_test PRIVATE Mira::workflow Mira::state_store)
mira_add_test(mira_m30_persona_test m30/m30_persona_test.cpp "contract;m30")



# ---------------------------------------------------------------------------
# M7 (DEC-009 Stage TM0): the tool module contract layer - governed capability
# catalog, fail-closed manifest parsing and deterministic negotiation. Pure
# computation over caller-supplied data; gates M7-TM0-G1..G5 live in the test.
# TM1 (registry lifecycle, DEC-009/DEC-042): origin trust, state machine,
# tombstone, negotiation trigger hooks and the Executor-routed deploy
# verification path; gates M7-TM1-G1..G6.
# MCP admission stage (DEC-039): listing -> out-of-process module conversion,
# session lifecycle downgrade-only mapping, DEC-015-consistent dispatcher and
# cancellation/deadline/shutdown closure; gates M7-MCP-G1..G6.
# TR0 stable references (DEC-040): reference syntax, refs-manifest extraction,
# resolution matrix and the Runnable/Degraded/Invalid compatibility projection;
# gates M7-TR0-G1..G6.
# ---------------------------------------------------------------------------

mira_add_test(mira_m7_tool_module_test m7/m7_tool_module_test.cpp contract)
mira_add_test(mira_m7_tool_module_registry_test m7/m7_tool_module_registry_test.cpp contract)
mira_add_test(mira_m7_tool_module_exposure_test m7/m7_tool_module_exposure_test.cpp contract)
mira_add_test(mira_m7_tool_module_mcp_test m7/m7_tool_module_mcp_test.cpp contract)

# The TR0 stable reference layer (DEC-040) is a workflow-plane contract: it
# consumes WorkflowDefinition plus the core exposure view, so it compiles into
# Mira::workflow and its gate matrix links the workflow library like the
# M9/M14 helpers do.
function(mira_add_m7_reference_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE
        Mira::core Mira::workflow Mira::simulator_adapter kairo::kairo)
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_include_directories(${name} SYSTEM PRIVATE
        "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(${name})
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${name} PRIVATE -Wno-deprecated-declarations)
    endif()
    mira_enable_sanitizers(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "contract" TIMEOUT 90)
endfunction()
mira_add_m7_reference_test(mira_m7_tool_reference_test m7/m7_tool_reference_test.cpp)
mira_add_m7_reference_test(mira_m7_tool_skill_test m7/m7_tool_skill_test.cpp)
# TR2 runtime wiring (DEC-040 section 18): IR v1.1 reference expression, the
# mount table, the publish-gate auto extraction, the create_run tool-compat
# admission gate with its Degraded event, the skill execution adapters and the
# Procedure memory sync; gates M7-TR2-G1..G6.
mira_add_m7_reference_test(mira_m7_tool_runtime_wiring_test m7/m7_tool_runtime_wiring_test.cpp)
mira_add_m7_reference_test(mira_m7_tool_runtime_skill_test m7/m7_tool_runtime_skill_test.cpp)
target_sources(mira_m7_tool_runtime_skill_test PRIVATE m7/m7_tool_runtime_skill_report.cpp)
target_link_libraries(mira_m7_tool_runtime_skill_test PRIVATE Mira::state_store)
if(MIRA_ENABLE_TSAN)
    target_sources(mira_m7_tool_runtime_skill_test PRIVATE m7/sqlite_wal_tsan.cpp)
endif()

if(TARGET mira_openssl_transport)
    add_executable(mira_m3_messages_probe m3/m3_messages_probe.cpp)
    target_link_libraries(mira_m3_messages_probe PRIVATE Mira::core Mira::net_transport Mira::openssl_transport kairo::kairo)
    target_include_directories(mira_m3_messages_probe SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/kairo/include")
    mira_enable_warnings(mira_m3_messages_probe)
    mira_enable_sanitizers(mira_m3_messages_probe)
endif()
