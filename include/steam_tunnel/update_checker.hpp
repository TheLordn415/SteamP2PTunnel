#pragma once

#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace steam_tunnel {

struct PublishedRelease {
    std::string version;
    std::string url;
};

enum class UpdateCheckState { idle, checking, checked, failed };

struct UpdateStatus {
    UpdateCheckState state{UpdateCheckState::idle};
    std::optional<PublishedRelease> available;
};

/** @brief Validates the stable release returned by the project's GitHub endpoint. */
[[nodiscard]] PublishedRelease parse_published_release(std::string_view response);

/** @brief Compares three-component version numbers, with an optional tag prefix. */
[[nodiscard]] bool is_newer_release(std::string_view candidate, std::string_view current) noexcept;

/** @brief Shares one background release check between all browser tabs. */
class UpdateChecker final {
  public:
    /** @brief Starts a check unless one is running. Call from the application thread. */
    void check(bool automatic = false);
    [[nodiscard]] UpdateStatus snapshot() const;
    /** @brief Stops and joins the request thread. Call from the application thread. */
    void stop() noexcept;

  private:
    mutable std::mutex mutex_;
    UpdateStatus status_;
    std::jthread worker_;
};

} // namespace steam_tunnel
