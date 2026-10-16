#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Result returned by a platform browser launch operation. */
struct BrowserLaunchResult {
    bool opened{};
    std::intptr_t error_code{};
};

/** @brief Injectable operation that asks the default browser to open one URL. */
using BrowserLaunchHandler = std::function<BrowserLaunchResult(std::string_view)>;

/** @brief Result of a guarded status page opening request. */
struct StatusPageOpenResult {
    std::string url;
    bool attempted{};
    bool opened{};
    std::intptr_t error_code{};
};

/** @brief Opens the local status page at most once during one application run. */
class StatusPageOpener final {
  public:
    /** @brief Constructs an opener backed by the Windows default-browser integration. */
    StatusPageOpener();

    /**
     * @brief Constructs an opener with an injectable browser launch operation.
     * @param browser_launcher Operation invoked for the first valid request.
     * @throws std::invalid_argument if the operation is empty.
     */
    explicit StatusPageOpener(BrowserLaunchHandler browser_launcher);

    /**
     * @brief Attempts to open the loopback status page once.
     * @param port Active local status HTTP port.
     * @return Launch result, with attempted=false after the first request.
     * @throws std::invalid_argument if port is zero.
     */
    [[nodiscard]] StatusPageOpenResult open_once(std::uint16_t port);

    /** @brief Opens the current UI after an explicit tray or repeated-launch activation.
     * This does not consume or reset the guarded automatic-opening attempt.
     */
    [[nodiscard]] StatusPageOpenResult open(std::uint16_t port);

    /** @brief Returns true after the first valid opening request. */
    [[nodiscard]] bool attempted() const noexcept;

  private:
    BrowserLaunchHandler browser_launcher_;
    bool attempted_{};
};

} // namespace steam_tunnel
