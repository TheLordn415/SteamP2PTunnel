#include "steam_tunnel/desktop_shell.hpp"

#include <Windows.h>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

TEST_CASE("Desktop activation forwards full Lobby IDs and shutdown on the owning thread") {
    const std::wstring key = L"SteamTunnel.NativeTest." + std::to_wstring(GetCurrentProcessId());
    constexpr std::uint64_t lobby_id = 18446744073709551614ULL;
    std::vector<std::uint64_t> activations;
    bool quit{};
    {
        steam_tunnel::DesktopShell primary{
            [&](const std::uint64_t id) { activations.push_back(id); }, [&] { quit = true; }, key,
            false};
        REQUIRE(primary.start());
        REQUIRE_FALSE(primary.tray_available());
        REQUIRE_THROWS_AS(primary.start(), std::logic_error);
        steam_tunnel::DesktopShell second{[](std::uint64_t) {}, [] {}, key, false};
        REQUIRE_FALSE(second.start(lobby_id));
        REQUIRE(activations.empty());
        primary.pump();
        REQUIRE(activations == std::vector<std::uint64_t>{lobby_id});
        steam_tunnel::DesktopShell reopen{[](std::uint64_t) {}, [] {}, key, false};
        REQUIRE_FALSE(reopen.start());
        primary.pump();
        REQUIRE(activations == std::vector<std::uint64_t>{lobby_id, 0});
        REQUIRE(PostMessageW(FindWindowW(key.c_str(), nullptr), WM_CLOSE, 0, 0));
        primary.pump();
        REQUIRE(quit);
    }
    REQUIRE(FindWindowW(key.c_str(), nullptr) == nullptr);
    steam_tunnel::DesktopShell restarted{[](std::uint64_t) {}, [] {}, key, false};
    REQUIRE(restarted.start());
}

TEST_CASE("Desktop shell rejects missing activation handlers") {
    REQUIRE_THROWS_AS((steam_tunnel::DesktopShell{{}, [] {}}), std::invalid_argument);
    REQUIRE_THROWS_AS((steam_tunnel::DesktopShell{[](std::uint64_t) {}, {}}),
                      std::invalid_argument);
}

TEST_CASE("Open tray menus keep the application pump responsive") {
    const std::wstring key = L"SteamTunnel.MenuTest." + std::to_wstring(GetCurrentProcessId());
    bool quit{};
    steam_tunnel::DesktopShell shell{[](std::uint64_t) {}, [&] { quit = true; }, key, false};
    REQUIRE(shell.start());
    const HWND window = FindWindowW(key.c_str(), nullptr);
    std::jthread dismiss{[window] {
        // Bound failure duration if a future implementation accidentally restores a modal menu.
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
        PostMessageW(window, WM_CANCELMODE, 0, 0);
    }};
    REQUIRE(PostMessageW(window, WM_APP + 1, 0, WM_CONTEXTMENU));
    const auto start = std::chrono::steady_clock::now();
    shell.pump();
    const auto duration = std::chrono::steady_clock::now() - start;
    REQUIRE(duration < std::chrono::milliseconds{400});
    REQUIRE(PostMessageW(window, WM_COMMAND, 2, 0));
    shell.pump();
    REQUIRE(quit);
    dismiss.join();
    shell.pump();
}
