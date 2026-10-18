#include "steam_tunnel/desktop_shell.hpp"
#include "steam_tunnel/resource_ids.h"

#include <Windows.h>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace {

struct MenuProbe {
    std::atomic_bool error_dialog{};
};

BOOL CALLBACK dismiss_error_dialog(HWND window, LPARAM context) {
    // EnumThreadWindows carries the test's non-owning context through the Win32 callback ABI.
    auto& probe = *reinterpret_cast<MenuProbe*>(context);
    std::array<wchar_t, 32> name{};
    GetClassNameW(window, name.data(), static_cast<int>(name.size()));
    if (std::wstring_view{name.data()} == L"#32770") {
        probe.error_dialog = true;
        PostMessageW(window, WM_COMMAND, IDOK, 0);
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void require_active_menu(HWND owner) {
    GUITHREADINFO state{};
    state.cbSize = sizeof(state);
    REQUIRE(GetGUIThreadInfo(GetCurrentThreadId(), &state));
    REQUIRE(state.hwndMenuOwner == owner);
    REQUIRE((state.flags & GUI_POPUPMENUMODE) != 0);
}

HWND active_popup() {
    HWND result{};
    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND window, LPARAM context) -> BOOL {
            std::array<wchar_t, 32> name{};
            GetClassNameW(window, name.data(), static_cast<int>(name.size()));
            if (std::wstring_view{name.data()} == L"#32768" && IsWindowVisible(window)) {
                *reinterpret_cast<HWND*>(context) = window;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
}

void select_menu_item(steam_tunnel::DesktopShell& shell, const int index) {
    const HWND popup = active_popup();
    REQUIRE(popup);
    MENUBARINFO info{};
    info.cbSize = sizeof(info);
    REQUIRE(GetMenuBarInfo(popup, OBJID_CLIENT, 0, &info));
    RECT item{};
    REQUIRE(GetMenuItemRect(nullptr, info.hMenu, index, &item));
    POINT click{item.left + 10, item.top + 5};
    REQUIRE(ScreenToClient(popup, &click));
    const auto point = MAKELPARAM(click.x, click.y);
    REQUIRE(PostMessageW(popup, WM_MOUSEMOVE, 0, point));
    REQUIRE(PostMessageW(popup, WM_LBUTTONDOWN, MK_LBUTTON, point));
    REQUIRE(PostMessageW(popup, WM_LBUTTONUP, 0, point));
    shell.pump();
}

void require_no_active_menu() {
    GUITHREADINFO state{};
    state.cbSize = sizeof(state);
    REQUIRE(GetGUIThreadInfo(GetCurrentThreadId(), &state));
    REQUIRE(state.hwndMenuOwner == nullptr);
    REQUIRE((state.flags & GUI_POPUPMENUMODE) == 0);
}

bool is_above(HWND upper, HWND lower) {
    for (HWND window = GetTopWindow(nullptr); window; window = GetWindow(window, GW_HWNDNEXT)) {
        if (window == upper)
            return true;
        if (window == lower)
            return false;
    }
    return false;
}

} // namespace

TEST_CASE("Application icon is embedded and loads at notification and window sizes") {
    const auto instance = GetModuleHandleW(nullptr);
    REQUIRE(FindResourceW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), MAKEINTRESOURCEW(14)));
    for (const int size : {16, 20, 24, 32, 48}) {
        const auto icon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                        IMAGE_ICON, size, size, LR_SHARED));
        REQUIRE(icon);
        ICONINFO info{};
        REQUIRE(GetIconInfo(icon, &info));
        BITMAP bitmap{};
        const auto bytes = GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap);
        if (info.hbmColor)
            DeleteObject(info.hbmColor);
        if (info.hbmMask)
            DeleteObject(info.hbmMask);
        REQUIRE(bytes == sizeof(bitmap));
        REQUIRE(bitmap.bmWidth == size);
        REQUIRE(bitmap.bmHeight == size);
    }
}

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

TEST_CASE("Tray menus reopen while active and keep the application pump responsive") {
    const std::wstring key = L"SteamTunnel.MenuTest." + std::to_wstring(GetCurrentProcessId());
    bool quit{};
    std::size_t opens{};
    steam_tunnel::DesktopShell shell{[&](std::uint64_t) { ++opens; }, [&] { quit = true; }, key,
                                     false};
    REQUIRE(shell.start());
    const HWND window = FindWindowW(key.c_str(), nullptr);
    MenuProbe probe;
    const DWORD owner_thread = GetCurrentThreadId();
    std::jthread dismiss{[&](const std::stop_token stop) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{3};
        while (!stop.stop_requested()) {
            EnumThreadWindows(owner_thread, dismiss_error_dialog, reinterpret_cast<LPARAM>(&probe));
            // Bound failures caused by either an error dialog or accidental modal tracking.
            if (std::chrono::steady_clock::now() >= deadline)
                PostMessageW(window, WM_CANCELMODE, 0, 0);
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
    }};
    for (const auto event : {WM_CONTEXTMENU, WM_CONTEXTMENU, WM_RBUTTONUP}) {
        REQUIRE(PostMessageW(window, WM_APP + 1, 0, event));
        const auto start = std::chrono::steady_clock::now();
        shell.pump();
        REQUIRE(std::chrono::steady_clock::now() - start < std::chrono::milliseconds{400});
        REQUIRE_FALSE(probe.error_dialog.load());
        require_active_menu(window);
    }
    select_menu_item(shell, 0);
    REQUIRE(opens == 1);
    REQUIRE_FALSE(quit);
    require_no_active_menu();
    REQUIRE(PostMessageW(window, WM_APP + 1, 0, WM_CONTEXTMENU));
    shell.pump();
    require_active_menu(window);
    REQUIRE(PostMessageW(active_popup(), WM_KEYDOWN, VK_ESCAPE, 0));
    shell.pump();
    require_no_active_menu();
    REQUIRE(opens == 1);
    REQUIRE_FALSE(quit);
    REQUIRE(PostMessageW(window, WM_APP + 1, 0, WM_CONTEXTMENU));
    shell.pump();
    require_active_menu(window);
    select_menu_item(shell, 2);
    REQUIRE(quit);
    REQUIRE(opens == 1);
    require_no_active_menu();
    REQUIRE_FALSE(probe.error_dialog.load());
    dismiss.request_stop();
    dismiss.join();
    shell.pump();
}

TEST_CASE("Tray menus appear above topmost overlays and release their temporary owner") {
    const std::wstring key = L"SteamTunnel.MenuZOrder." + std::to_wstring(GetCurrentProcessId());
    steam_tunnel::DesktopShell shell{[](std::uint64_t) {}, [] {}, key, false};
    REQUIRE(shell.start());
    const HWND owner = FindWindowW(key.c_str(), nullptr);
    REQUIRE_FALSE(IsWindowVisible(owner));
    using WindowHandle = std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)>;
    const WindowHandle overlay{CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC",
                                               L"Tray overlay test", WS_POPUP | WS_VISIBLE, -32000,
                                               -32000, 1, 1, nullptr, nullptr,
                                               GetModuleHandleW(nullptr), nullptr),
                               &DestroyWindow};
    REQUIRE(overlay);
    REQUIRE(PostMessageW(owner, WM_APP + 1, 0, WM_CONTEXTMENU));
    shell.pump();
    const HWND popup = active_popup();
    REQUIRE(popup);
    REQUIRE(IsWindowVisible(owner));
    RECT owner_bounds{};
    REQUIRE(GetWindowRect(owner, &owner_bounds));
    REQUIRE(owner_bounds.right == owner_bounds.left);
    REQUIRE(owner_bounds.bottom == owner_bounds.top);
    REQUIRE((GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0);
    REQUIRE((GetWindowLongPtrW(popup, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    REQUIRE(is_above(popup, overlay.get()));
    REQUIRE(PostMessageW(popup, WM_KEYDOWN, VK_ESCAPE, 0));
    shell.pump();
    require_no_active_menu();
    REQUIRE_FALSE(IsWindowVisible(owner));
    REQUIRE((GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0);
    REQUIRE((GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_APPWINDOW) == 0);
}
