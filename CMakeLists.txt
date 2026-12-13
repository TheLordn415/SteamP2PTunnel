cmake_minimum_required(VERSION 3.25)

project(
    SteamP2PTunnel
    VERSION 0.4.3
    DESCRIPTION "TCP and UDP tunnel over SteamNetworkingSockets"
    LANGUAGES CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "Steam P2P Tunnel currently supports Windows only")
endif()
enable_language(RC)
option(STEAM_TUNNEL_BUILD_TESTS "Build Steam P2P Tunnel tests" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(asio CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(Steamworks REQUIRED)

configure_file(
    cmake/version.hpp.in
    generated/steam_tunnel/version.hpp
    @ONLY
)
configure_file(cmake/version.rc.h.in generated/steam_tunnel/version.rc.h @ONLY)

add_library(steam_tunnel_core STATIC
    src/client_listeners.cpp
    src/cli.cpp
    src/config.cpp
    src/control.cpp
    src/desktop_shell.cpp
    src/lobby_invitations.cpp
    src/log_file.cpp
    src/log_actions.cpp
    src/logging.cpp
    src/receive_loop.cpp
    src/repeated_event_throttle.cpp
    src/runtime_paths.cpp
    src/session_event_logger.cpp
    src/session_nonce.cpp
    src/status_snapshot.cpp
    src/status_http_server.cpp
    src/status_page_opener.cpp
    src/tcp_connector.cpp
    src/tcp_server.cpp
    src/tunnel_protocol.cpp
    src/tunnel_session.cpp
    src/udp_forwarder.cpp
    src/update_checker.cpp
)

target_compile_features(steam_tunnel_core PUBLIC cxx_std_20)
target_include_directories(steam_tunnel_core
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
)
target_link_libraries(steam_tunnel_core
    PUBLIC
        asio::asio
        CLI11::CLI11
        bcrypt
        nlohmann_json::nlohmann_json
        shell32
        ole32
        uuid
        spdlog::spdlog
    PRIVATE
        advapi32
        winhttp
)
target_compile_definitions(steam_tunnel_core
    PUBLIC
        ASIO_STANDALONE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        _WIN32_WINNT=0x0A00
)

if(MSVC)
    target_compile_options(steam_tunnel_core PRIVATE /W4 /permissive- /utf-8)
    set_property(
        TARGET steam_tunnel_core
        PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
else()
    target_compile_options(steam_tunnel_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_library(steam_tunnel_steam STATIC
    src/lobby_manager.cpp
    src/steam_runtime.cpp
    src/steam_transport.cpp
)
target_compile_features(steam_tunnel_steam PUBLIC cxx_std_20)
target_include_directories(steam_tunnel_steam
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
)
target_link_libraries(steam_tunnel_steam
    PUBLIC
        steam_tunnel_core
        Steamworks::Steamworks
)

if(MSVC)
    target_compile_options(steam_tunnel_steam PRIVATE /W4 /permissive- /utf-8)
    set_property(
        TARGET steam_tunnel_steam
        PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
else()
    target_compile_options(steam_tunnel_steam PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(steam-tunnel WIN32
    resources/windows/application.rc
    src/application.cpp
    src/main.cpp
)
target_include_directories(steam-tunnel PRIVATE resources/windows)
target_compile_features(steam-tunnel PRIVATE cxx_std_20)
target_link_libraries(steam-tunnel
    PRIVATE
        steam_tunnel_core
        steam_tunnel_steam
)
set_target_properties(steam-tunnel PROPERTIES OUTPUT_NAME "steam-tunnel")
set_property(TARGET steam-tunnel APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/styles.css"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/app.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/logo.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/copy.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/check.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/friends.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/invite.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/power.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/flags/en.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/flags/ru.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/flags/uk.svg"
)

if(MSVC)
    target_compile_options(steam-tunnel PRIVATE /W4 /permissive- /utf-8)
    set_property(
        TARGET steam-tunnel
        PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
else()
    target_compile_options(steam-tunnel PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_custom_command(TARGET steam-tunnel POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:Steamworks::Steamworks>"
        "$<TARGET_FILE_DIR:steam-tunnel>"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/web"
        "$<TARGET_FILE_DIR:steam-tunnel>/web"
    VERBATIM
)

install(TARGETS steam-tunnel RUNTIME DESTINATION .)
install(FILES
    "${Steamworks_ROOT}/redistributable_bin/win64/steam_api64.dll"
    config/steam_appid.txt
    config/config.example.json
    LICENSE.txt
    LICENSES.txt
    README.md
    USER-GUIDE.md
    DESTINATION .
)
install(PROGRAMS
    host.bat
    client.bat
    DESTINATION .
)
install(DIRECTORY web DESTINATION .)

if(STEAM_TUNNEL_BUILD_TESTS)
    include(CTest)
    find_package(Catch2 3 CONFIG REQUIRED)

    add_executable(steam_tunnel_ui_fixture tests/ui_fixture.cpp resources/windows/application.rc)
    target_include_directories(steam_tunnel_ui_fixture PRIVATE resources/windows)
    target_link_libraries(steam_tunnel_ui_fixture PRIVATE steam_tunnel_core)
    if(MSVC)
        target_compile_options(steam_tunnel_ui_fixture PRIVATE /W4 /permissive- /utf-8)
        set_property(TARGET steam_tunnel_ui_fixture PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()

    add_executable(steam_tunnel_unit_tests
        tests/cli_tests.cpp
        tests/config_tests.cpp
        tests/control_tests.cpp
        tests/desktop_shell_tests.cpp
        tests/lobby_metadata_tests.cpp
        tests/log_file_tests.cpp
        tests/repeated_event_throttle_tests.cpp
        tests/runtime_paths_tests.cpp
        tests/session_event_logger_tests.cpp
        tests/session_nonce_tests.cpp
        tests/status_snapshot_tests.cpp
        tests/status_page_opener_tests.cpp
        tests/steam_transport_tests.cpp
        tests/tunnel_protocol_tests.cpp
        tests/update_checker_tests.cpp
    )
    add_executable(steam_tunnel_integration_tests
        tests/client_listeners_tests.cpp
        tests/receive_loop_tests.cpp
        tests/status_http_server_tests.cpp
        tests/tcp_tests.cpp
        tests/tunnel_session_tests.cpp
        tests/udp_tests.cpp
    )

    function(configure_steam_tunnel_test target_name)
        target_sources(${target_name} PRIVATE resources/windows/application.rc)
        target_include_directories(${target_name} PRIVATE resources/windows)
        target_link_libraries(${target_name}
            PRIVATE
                steam_tunnel_core
                steam_tunnel_steam
                Catch2::Catch2WithMain
        )

        if(MSVC)
            target_compile_options(${target_name} PRIVATE /W4 /permissive- /utf-8)
            set_property(
                TARGET ${target_name}
                PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
            )
        else()
            target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
        endif()

        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:Steamworks::Steamworks>"
                "$<TARGET_FILE_DIR:${target_name}>"
            VERBATIM
        )
    endfunction()

    configure_steam_tunnel_test(steam_tunnel_unit_tests)
    configure_steam_tunnel_test(steam_tunnel_integration_tests)

    include(Catch)
    catch_discover_tests(steam_tunnel_unit_tests
        TEST_PREFIX "unit: "
        PROPERTIES LABELS "unit"
    )
    catch_discover_tests(steam_tunnel_integration_tests
        TEST_PREFIX "integration: "
        PROPERTIES LABELS "integration"
    )

    add_test(NAME application_version COMMAND steam-tunnel version)
    set_tests_properties(application_version PROPERTIES
        LABELS "smoke"
        PASS_REGULAR_EXPRESSION "Steam P2P Tunnel ${PROJECT_VERSION}"
    )
    add_test(NAME application_help COMMAND steam-tunnel --help)
    set_tests_properties(application_help PROPERTIES
        LABELS "smoke"
        PASS_REGULAR_EXPRESSION "SUBCOMMANDS:"
    )
endif()
