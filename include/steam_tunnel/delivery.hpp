#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace steam_tunnel {

/** @brief Selects the SteamNetworkingSockets delivery guarantees for one tunnel frame. */
enum class DeliveryMode : std::uint8_t {
    reliable,
    unreliable_no_delay,
};

/** @brief Reports whether Steam accepted a frame into its local send queue. */
enum class SendOutcome : std::uint8_t {
    queued,
    dropped,
};

/** @brief Transport send capacity observed at a single point in time. */
struct SendQueueStatus {
    std::size_t pending_bytes{};
    std::size_t unacked_bytes{};
    int rate_bytes_per_second{};
    std::optional<std::chrono::microseconds> estimated_wait;

    [[nodiscard]] std::size_t buffered_bytes() const noexcept {
        return pending_bytes + unacked_bytes;
    }
};

/** @brief Local timestamps for an inbound Steam message, sampled in diagnostic mode. */
struct TransportReceiveTiming {
    std::chrono::steady_clock::time_point polled_at;
    std::optional<std::chrono::microseconds> steam_receive_wait;
};

} // namespace steam_tunnel
