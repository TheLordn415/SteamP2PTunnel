#pragma once

#include "steam_tunnel/control.hpp"
#include "steam_tunnel/log_file.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Runs clipboard and save-dialog work on its own Windows STA, independently of Steam. */
class LogActions final {
  public:
    /** @brief Optional deterministic picker for tests; production uses IFileSaveDialog. */
    using SavePicker =
        std::function<std::optional<std::filesystem::path>(const LogSnapshot&, std::stop_token)>;
    explicit LogActions(std::shared_ptr<LogFile> file, SavePicker picker = {});
    ~LogActions();
    LogActions(const LogActions&) = delete;
    LogActions& operator=(const LogActions&) = delete;
    /** @brief Starts one operation; false means another log operation is already running. */
    [[nodiscard]] bool submit(ControlAction action, std::string id, std::string language = "auto");
    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] std::vector<ControlResult> take_results();
    /** @brief Cancels the native dialog/copy and joins the worker; safe to repeat. */
    void shutdown() noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace steam_tunnel
