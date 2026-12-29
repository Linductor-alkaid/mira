cmake_minimum_required(VERSION 3.20)
project(MiraHeaderCheck LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Reviewed host surface, also catch unlisted public headers added by accident.
set(PUBLIC_HEADERS
    mira/adapters/image/png.hpp
    mira/adapters/net/mbedtls_tls.hpp
    mira/adapters/net/mcp_digest.hpp
    mira/adapters/net/openssl_tls.hpp
    mira/adapters/net/socket_transport.hpp
    mira/adapters/simulator/simulator_environment.hpp
    mira/basic_tool_adapter.hpp
    mira/coordinates.hpp
    mira/core_contracts.hpp
    mira/digest.hpp
    mira/environment.hpp
    mira/json.hpp
    mira/managed_conversation.hpp
    mira/model_contracts.hpp
    mira/model_preview.hpp
    mira/model_profile.hpp
    mira/model_transport.hpp
    mira/observation.hpp
    mira/provider.hpp
    mira/sensitivity.hpp
    mira/version.hpp
)
file(GLOB_RECURSE DISTRIBUTED RELATIVE "${MIRA_INCLUDE_DIR}" "${MIRA_INCLUDE_DIR}/mira/*")
list(SORT PUBLIC_HEADERS)
list(SORT DISTRIBUTED)
if(NOT "${PUBLIC_HEADERS}" STREQUAL "${DISTRIBUTED}")
    message(FATAL_ERROR "Unexpected host header inventory: ${DISTRIBUTED}")
endif()
foreach(HEADER IN LISTS PUBLIC_HEADERS)
    string(REPLACE "/" "_" TARGET_NAME "${HEADER}")
    string(REPLACE "." "_" TARGET_NAME "${TARGET_NAME}")
    set(SOURCE_FILE "${CMAKE_CURRENT_BINARY_DIR}/${TARGET_NAME}.cpp")
    file(WRITE "${SOURCE_FILE}" "#include <${HEADER}>\nint main() { return 0; }\n")
    add_executable("header_${TARGET_NAME}" "${SOURCE_FILE}")
    target_include_directories("header_${TARGET_NAME}" PRIVATE "${MIRA_INCLUDE_DIR}")
    if(HEADER STREQUAL "mira/adapters/net/socket_transport.hpp")
        target_include_directories("header_${TARGET_NAME}" SYSTEM PRIVATE
            "${KAIRO_INCLUDE_DIR}")
    endif()
endforeach()
