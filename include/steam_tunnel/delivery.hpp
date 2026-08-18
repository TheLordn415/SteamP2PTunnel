#pragma once

#include <cstdint>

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

} // namespace steam_tunnel
