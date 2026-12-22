cmake_minimum_required(VERSION 3.20)
project(MiraInstalledConsumer LANGUAGES CXX)

if(MIRA_SOURCE_DIR)
    add_subdirectory("${MIRA_SOURCE_DIR}" mira)
else()
    find_package(Mira 1.0.0 EXACT CONFIG REQUIRED)
    find_package(kairo 0.6 CONFIG REQUIRED)
    function(check_retired_version)
        find_package(Mira 0.1 QUIET CONFIG PATHS "${Mira_DIR}" NO_DEFAULT_PATH)
        if(Mira_FOUND)
            message(FATAL_ERROR "Retired Mira 0.1 unexpectedly matches the new package")
        endif()
    endfunction()
    check_retired_version()
endif()

add_executable(mira_installed_consumer main.cpp)
target_link_libraries(mira_installed_consumer PRIVATE
    Mira::memory_host Mira::simulator_adapter Mira::net_transport
    kairo::kairo)
if(TARGET Mira::png_adapter)
    target_link_libraries(mira_installed_consumer PRIVATE Mira::png_adapter)
    target_compile_definitions(mira_installed_consumer PRIVATE MIRA_CONSUMER_HAS_PNG)
endif()
if(TARGET Mira::openssl_transport)
    target_link_libraries(mira_installed_consumer PRIVATE Mira::openssl_transport)
    target_compile_definitions(mira_installed_consumer PRIVATE MIRA_CONSUMER_HAS_OPENSSL)
endif()
if(TARGET Mira::mbedtls_transport)
    target_link_libraries(mira_installed_consumer PRIVATE Mira::mbedtls_transport)
    target_compile_definitions(mira_installed_consumer PRIVATE MIRA_CONSUMER_HAS_MBEDTLS)
    # Mira::mbedtls_transport is a shared library; Windows consumers need its
    # DLL next to the executable at runtime (installed packages have no
    # build-tree PATH injection).
    if(WIN32)
        add_custom_command(TARGET mira_installed_consumer POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:Mira::mbedtls_transport>
                    $<TARGET_FILE_DIR:mira_installed_consumer>)
    endif()
endif()
target_compile_features(mira_installed_consumer PRIVATE cxx_std_20)
