#include "steam_tunnel/status_page_opener.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <stdexcept>
#include <utility>

namespace steam_tunnel {
namespace {

BrowserLaunchResult open_in_default_browser(const std::string_view url) {
    const std::wstring wide_url{url.begin(), url.end()};
    const HINSTANCE result =
        ShellExecuteW(nullptr, L"open", wide_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);

    // ShellExecuteW encodes either an error code or success in its pointer-sized return value.
    const std::intptr_t native_result = reinterpret_cast<std::intptr_t>(result);
    if (native_result > 32) {
        return {.opened = true, .error_code = 0};
    }
    return {.opened = false, .error_code = native_result};
}

} // namespace

StatusPageOpener::StatusPageOpener() : browser_launcher_{open_in_default_browser} {}

StatusPageOpener::StatusPageOpener(BrowserLaunchHandler browser_launcher)
    : browser_launcher_{std::move(browser_launcher)} {
    if (!browser_launcher_) {
        throw std::invalid_argument("Browser launch handler must not be empty");
    }
}

StatusPageOpenResult StatusPageOpener::open_once(const std::uint16_t port) {
    if (port == 0U) {
        throw std::invalid_argument("Status page port must not be zero");
    }
    if (attempted_) {
        return {};
    }
    attempted_ = true;

    return open(port);
}

StatusPageOpenResult StatusPageOpener::open(const std::uint16_t port) {
    if (port == 0U)
        throw std::invalid_argument("Status page port must not be zero");
    StatusPageOpenResult result{
        .url = "http://127.0.0.1:" + std::to_string(port) + '/',
        .attempted = true,
    };
    const BrowserLaunchResult launch = browser_launcher_(result.url);
    result.opened = launch.opened;
    result.error_code = launch.error_code;
    return result;
}

bool StatusPageOpener::attempted() const noexcept { return attempted_; }

} // namespace steam_tunnel
