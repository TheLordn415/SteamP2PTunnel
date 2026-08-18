#include "steam_tunnel/runtime_paths.hpp"

#include <Windows.h>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace steam_tunnel {
namespace {

std::filesystem::path executable_directory() {
    constexpr std::size_t maximum_buffer_size = 32768U;
    std::wstring buffer(260U, L'\0');
    for (;;) {
        const DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0U) {
            throw std::runtime_error("Cannot determine the executable path");
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path{buffer}.parent_path();
        }
        if (buffer.size() == maximum_buffer_size) {
            break;
        }
        buffer.resize(std::min(buffer.size() * 2U, maximum_buffer_size));
    }
    throw std::runtime_error("Executable path exceeds the supported Windows path length");
}

} // namespace

RuntimePaths
resolve_runtime_paths(const std::optional<std::filesystem::path>& explicit_config_path) {
    RuntimePaths paths;
    paths.executable_directory = executable_directory();
    paths.config =
        explicit_config_path ? *explicit_config_path : paths.executable_directory / "config.json";
    paths.steam_app_id = paths.executable_directory / "steam_appid.txt";
    paths.status_web_root = paths.executable_directory / "web";
    return paths;
}

} // namespace steam_tunnel
