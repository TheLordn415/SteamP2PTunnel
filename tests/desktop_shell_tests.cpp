#include "steam_tunnel/desktop_shell.hpp"

#include <Windows.h>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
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
