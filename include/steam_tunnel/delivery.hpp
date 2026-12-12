#pragma once

#include <chrono>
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

/** @brief Local timestamps for an inbound Steam message, sampled in diagnostic mode. */
struct TransportReceiveTiming {
    std::chrono::steady_clock::time_point polled_at;
    std::optional<std::chrono::microseconds> steam_receive_wait;
};

} // namespace steam_tunnel
