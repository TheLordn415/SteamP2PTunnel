#include "steam_tunnel/update_checker.hpp"

#include "steam_tunnel/version.hpp"

#include <Windows.h>
#include <winhttp.h>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::string_view release_url =
    "https://github.com/TheLordn415/SteamP2PTunnel/releases/tag/";
constexpr char cache_key[] = "Software\\Steam P2P Tunnel";
constexpr char cache_value[] = "StableReleaseCheck";
constexpr std::size_t maximum_response_bytes = 256U * 1024U;
constexpr auto check_timeout = std::chrono::seconds{10};
constexpr auto automatic_check_interval = std::chrono::days{1};

using Version = std::array<std::uint32_t, 3>;

std::optional<Version> parse_version(std::string_view text) noexcept {
    if (text.starts_with('v') || text.starts_with('V'))
        text.remove_prefix(1);
    if (text.empty())
        return std::nullopt;
    Version version{};
    for (std::size_t index = 0; index < version.size(); ++index) {
        const auto* end = text.data() + text.size();
        const auto [next, ec] = std::from_chars(text.data(), end, version[index]);
        if (ec != std::errc{})
            return std::nullopt;
        if (index == version.size() - 1U)
            return next == end ? std::optional{version} : std::nullopt;
        if (next == end || *next != '.')
            return std::nullopt;
        text.remove_prefix(static_cast<std::size_t>(next - text.data()) + 1U);
    }
    return std::nullopt;
}

struct InternetCloser {
    void operator()(void* handle) const noexcept { WinHttpCloseHandle(handle); }
};

using InternetHandle = std::unique_ptr<void, InternetCloser>;

void require_winhttp(bool ok, const char* operation) {
    if (!ok)
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                operation);
}

PublishedRelease request_release(std::stop_token stop) {
    const auto deadline = std::chrono::steady_clock::now() + check_timeout;
    const InternetHandle session{WinHttpOpen(L"SteamP2PTunnel Update Checker/1.0",
                                             WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                             WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    require_winhttp(!!session, "WinHttpOpen");
    require_winhttp(WinHttpSetTimeouts(session.get(), 2500, 2500, 2500, 2500),
                    "WinHttpSetTimeouts");
    const InternetHandle connection{
        WinHttpConnect(session.get(), L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0)};
    require_winhttp(!!connection, "WinHttpConnect");
    const InternetHandle request{WinHttpOpenRequest(
        connection.get(), L"GET", L"/repos/TheLordn415/SteamP2PTunnel/releases/latest", nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    require_winhttp(!!request, "WinHttpOpenRequest");
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    require_winhttp(WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled,
                                     sizeof(disabled)),
                    "WinHttpSetOption");
    DWORD logon_policy = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    require_winhttp(WinHttpSetOption(request.get(), WINHTTP_OPTION_AUTOLOGON_POLICY, &logon_policy,
                                     sizeof(logon_policy)),
                    "WinHttpSetOption");
    constexpr wchar_t headers[] = L"Accept: application/vnd.github+json\r\n"
                                  L"X-GitHub-Api-Version: 2022-11-28\r\n";
    require_winhttp(WinHttpSendRequest(request.get(), headers, ARRAYSIZE(headers) - 1U,
                                       WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
                    "WinHttpSendRequest");
    require_winhttp(WinHttpReceiveResponse(request.get(), nullptr), "WinHttpReceiveResponse");

    DWORD code{};
    DWORD code_size = sizeof(code);
    require_winhttp(WinHttpQueryHeaders(
                        request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &code_size, WINHTTP_NO_HEADER_INDEX),
                    "WinHttpQueryHeaders");
    if (code != 200)
        throw std::runtime_error("GitHub Releases API returned HTTP " + std::to_string(code));

    std::string body;
    std::array<char, 8192> buffer{};
    for (;;) {
        if (stop.stop_requested() || std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("GitHub Releases API request timed out or was cancelled");
        DWORD read{};
        require_winhttp(
            WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &read),
            "WinHttpReadData");
        if (read == 0)
            break;
        if (body.size() + read > maximum_response_bytes)
            throw std::runtime_error("GitHub Releases API response is too large");
        body.append(buffer.data(), read);
    }
    return parse_published_release(body);
}

void set_available_release(UpdateStatus& status, PublishedRelease release) {
    if (is_newer_release(release.version, application_version))
        status.available = std::move(release);
}

std::optional<UpdateStatus> cached_check() {
    std::array<char, 96> buffer{};
    DWORD size = static_cast<DWORD>(buffer.size());
    if (RegGetValueA(HKEY_CURRENT_USER, cache_key, cache_value, RRF_RT_REG_SZ, nullptr,
                     buffer.data(), &size) != ERROR_SUCCESS ||
        size < 2)
        return std::nullopt;
    const std::string_view record{buffer.data(), size - 1U};
    std::int64_t timestamp{};
    const auto [separator, error] =
        std::from_chars(record.data(), record.data() + record.size(), timestamp);
    if (error != std::errc{} || separator == record.data() + record.size() || *separator != ' ')
        return std::nullopt;
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    if (timestamp < 0 || timestamp > now ||
        std::chrono::seconds{now - timestamp} >= automatic_check_interval)
        return std::nullopt;

    const auto tag = record.substr(static_cast<std::size_t>(separator - record.data()) + 1U);
    if (tag.empty())
        return UpdateStatus{UpdateCheckState::failed};
    if (!parse_version(tag))
        return std::nullopt;
    UpdateStatus result{UpdateCheckState::checked};
    set_available_release(result, {std::string{tag}, std::string{release_url} + std::string{tag}});
    return result;
}

void save_check(std::string_view tag) {
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    const auto record = std::to_string(now) + ' ' + std::string{tag};
    const auto code = RegSetKeyValueA(HKEY_CURRENT_USER, cache_key, cache_value, REG_SZ,
                                      record.c_str(), static_cast<DWORD>(record.size() + 1U));
    if (code != ERROR_SUCCESS)
        spdlog::debug("Unable to cache the update check in the user registry: {}", code);
}

} // namespace

PublishedRelease parse_published_release(std::string_view response) {
    const auto document = nlohmann::json::parse(response);
    auto tag = document.at("tag_name").get<std::string>();
    auto url = document.at("html_url").get<std::string>();
    if (document.at("draft").get<bool>() || document.at("prerelease").get<bool>() ||
        !parse_version(tag) || url != std::string{release_url} + tag) {
        throw std::runtime_error("GitHub returned an unexpected release");
    }
    return {std::move(tag), std::move(url)};
}

bool is_newer_release(std::string_view candidate, std::string_view current) noexcept {
    const auto candidate_version = parse_version(candidate);
    const auto current_version = parse_version(current);
    return candidate_version && current_version && *candidate_version > *current_version;
}

void UpdateChecker::check(bool automatic) {
    if (snapshot().state == UpdateCheckState::checking)
        return;
    if (worker_.joinable())
        worker_.join();

    std::scoped_lock lock{mutex_};
    if (automatic) {
        if (const auto cached = cached_check()) {
            status_ = *cached;
            return;
        }
    }
    worker_ = std::jthread{[this](std::stop_token stop) {
        if (stop.stop_requested())
            return;
        UpdateStatus result{UpdateCheckState::failed};
        std::string tag;
        try {
            auto release = request_release(stop);
            tag = release.version;
            set_available_release(result, std::move(release));
            result.state = UpdateCheckState::checked;
        } catch (const std::exception& error) {
            if (!stop.stop_requested())
                spdlog::warn("Update check failed: {}", error.what());
        }
        if (!stop.stop_requested()) {
            try {
                save_check(tag);
            } catch (const std::exception& error) {
                spdlog::debug("Unable to cache the update check: {}", error.what());
            }
        }
        std::scoped_lock result_lock{mutex_};
        status_ = std::move(result);
    }};
    status_.state = UpdateCheckState::checking;
}

UpdateStatus UpdateChecker::snapshot() const {
    std::scoped_lock lock{mutex_};
    return status_;
}

void UpdateChecker::stop() noexcept {
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
}

} // namespace steam_tunnel
