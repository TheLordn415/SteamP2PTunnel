#include "steam_tunnel/runtime_paths.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <string>

namespace {

class CurrentPathGuard final {
  public:
    CurrentPathGuard() : original_{std::filesystem::current_path()} {}
    ~CurrentPathGuard() { std::filesystem::current_path(original_); }

    CurrentPathGuard(const CurrentPathGuard&) = delete;
    CurrentPathGuard& operator=(const CurrentPathGuard&) = delete;

  private:
    std::filesystem::path original_;
};

} // namespace

TEST_CASE("Default runtime files are resolved relative to the executable") {
    const steam_tunnel::RuntimePaths before = steam_tunnel::resolve_runtime_paths();
    CurrentPathGuard current_path_guard;
    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path alternate_directory =
        std::filesystem::temp_directory_path() /
        ("steam-tunnel-working-directory-" + std::to_string(suffix));
    std::filesystem::create_directory(alternate_directory);
    std::filesystem::current_path(alternate_directory);

    const steam_tunnel::RuntimePaths after = steam_tunnel::resolve_runtime_paths();
    REQUIRE(after.executable_directory == before.executable_directory);
    REQUIRE(after.config == before.executable_directory / "config.json");
    REQUIRE(after.steam_app_id == before.executable_directory / "steam_appid.txt");
    REQUIRE(after.status_web_root == before.executable_directory / "web");

    std::filesystem::current_path(before.executable_directory);
    std::error_code ignored;
    std::filesystem::remove(alternate_directory, ignored);
}

TEST_CASE("Explicit configuration path is retained") {
    const std::filesystem::path explicit_path{"custom/config.json"};
    const steam_tunnel::RuntimePaths paths = steam_tunnel::resolve_runtime_paths(explicit_path);
    REQUIRE(paths.config == explicit_path);
}
