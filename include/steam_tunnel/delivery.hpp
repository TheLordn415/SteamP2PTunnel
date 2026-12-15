#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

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

/** @brief Where a UDP datagram was discarded on this peer. */
enum class UdpDropReason : std::uint8_t {
    not_ready,
    invalid_size,
    steam_queue_limit,
    steam_rejected,
    local_unavailable,
    local_queue_full,
    local_socket_error,
    local_foreign_endpoint,
    steam_queue_delay,
    count,
};

/** @brief Extra send buffer reserved for the UDP lane in a combined connection. */
[[nodiscard]] constexpr std::size_t udp_lane_queue_limit(const std::size_t queue_limit) noexcept {
    return std::min(queue_limit, std::size_t{64U * 1024U});
}

/** @brief Transport send capacity observed at a single point in time. */
struct SendQueueStatus {
    std::size_t pending_bytes{};
    std::size_t unacked_bytes{};
    int rate_bytes_per_second{};
    std::optional<std::chrono::microseconds> estimated_wait;
    bool dedicated_udp_lane{};

    [[nodiscard]] std::size_t buffered_bytes() const noexcept {
        return pending_bytes + unacked_bytes;
    }
};

/** @brief Timing of the SDK poll that returned an inbound message. */
struct ReceivePollContext {
    std::optional<std::chrono::microseconds> gap;
    std::chrono::microseconds call{};
    std::optional<std::chrono::microseconds> clock_sample;
    std::size_t messages{};
    std::optional<std::size_t> previous_messages;
    std::string_view longest_stage{"none"}; // Application stage names have static storage.
    std::chrono::microseconds longest_stage_time{};
};

/** @brief Local timestamps for an inbound Steam message, sampled in diagnostic mode. */
struct TransportReceiveTiming {
    std::chrono::steady_clock::time_point polled_at;
    std::optional<std::chrono::microseconds> steam_receive_wait;
    std::optional<ReceivePollContext> poll;
};

} // namespace steam_tunnel
