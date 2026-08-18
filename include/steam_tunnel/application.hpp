#pragma once

#include "steam_tunnel/cli.hpp"

#include <memory>

namespace steam_tunnel {

/** @brief Coordinates configuration, Steam, Lobby, P2P, local I/O, and shutdown lifetimes. */
class Application final {
  public:
    Application();
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;
    Application(Application&&) = delete;
    Application& operator=(Application&&) = delete;

    /**
     * @brief Executes the selected command until completion or user shutdown.
     * @param options Validated command-line values.
     * @return Process exit code: zero on success, nonzero on failure.
     */
    [[nodiscard]] int run(const CliOptions& options);

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace steam_tunnel
