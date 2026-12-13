#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <stop_token>

namespace steam_tunnel {

inline constexpr auto receive_poll_interval = std::chrono::milliseconds{2};

/** @brief Measured wait before the current iteration of the receive loop. */
struct ReceiveWaitSample {
    std::chrono::microseconds elapsed;
    bool high_resolution;
};

/** @brief Polls immediately, then uses a cancellable Windows timer between iterations. */
void run_receive_loop(std::stop_token stop,
                      const std::function<void(std::optional<ReceiveWaitSample>)>& poll);

} // namespace steam_tunnel
