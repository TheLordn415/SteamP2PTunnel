#pragma once

#include <filesystem>
#include <optional>

namespace steam_tunnel {

struct RuntimePaths {
    std::filesystem::path executable_directory;
    std::filesystem::path config;
    std::filesystem::path steam_app_id;
    std::filesystem::path status_web_root;
};

[[nodiscard]] RuntimePaths resolve_runtime_paths(
    const std::optional<std::filesystem::path>& explicit_config_path = std::nullopt);

} // namespace steam_tunnel
