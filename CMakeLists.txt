cmake_minimum_required(VERSION 3.25)

project(
    SteamP2PTunnel
    VERSION 0.1.0
    DESCRIPTION "TCP tunnel over SteamNetworkingSockets"
    LANGUAGES CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "Steam P2P Tunnel currently supports Windows only")
endif()
option(STEAM_TUNNEL_BUILD_TESTS "Build Steam P2P Tunnel tests" ON)

find_package(asio CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

configure_file(
    cmake/version.hpp.in
    generated/steam_tunnel/version.hpp
    @ONLY
)

add_library(steam_tunnel_core STATIC
    src/cli.cpp
    src/config.cpp
    src/tunnel_protocol.cpp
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
        nlohmann_json::nlohmann_json
        spdlog::spdlog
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

if(STEAM_TUNNEL_BUILD_TESTS)
    include(CTest)
    find_package(Catch2 3 CONFIG REQUIRED)

    add_executable(steam_tunnel_unit_tests
        tests/cli_tests.cpp
        tests/config_tests.cpp
        tests/tunnel_protocol_tests.cpp
    )
    target_link_libraries(steam_tunnel_unit_tests
        PRIVATE
            steam_tunnel_core
            Catch2::Catch2WithMain
    )

    if(MSVC)
        target_compile_options(steam_tunnel_unit_tests PRIVATE /W4 /permissive- /utf-8)
        set_property(
            TARGET steam_tunnel_unit_tests
            PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    else()
        target_compile_options(steam_tunnel_unit_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    include(Catch)
    catch_discover_tests(steam_tunnel_unit_tests)
endif()
