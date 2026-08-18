#pragma once

#include "steam_tunnel/repeated_event_throttle.hpp"
#include "steam_tunnel/tunnel_session.hpp"

#include <chrono>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Routes structured events from one peer session to the configured logger. */
class SessionEventLogger final {
  public:
    /**
     * @brief Creates a per-session logger with independent UDP error throttling.
     * @param peer_label Human-readable Steam peer identity.
     * @param udp_error_interval Minimum interval between identical UDP runtime errors.
     */
    explicit SessionEventLogger(
        std::string peer_label,
        std::chrono::steady_clock::duration udp_error_interval = std::chrono::seconds{30});

    /**
     * @brief Routes one event to trace, info, or warning according to its semantic kind.
     * @param state Current aggregate session state.
     * @param event_kind Semantic event category supplied by TunnelSession.
     * @param reason Human-readable event detail, valid only for the duration of this call.
     * @param now Monotonic timestamp used for deterministic throttling.
     * @note Calls for one instance must be externally serialized.
     */
    void log(SessionState state, SessionEventKind event_kind, std::string_view reason,
             std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

  private:
    std::string peer_label_;
    RepeatedEventThrottle udp_error_throttle_;
};

} // namespace steam_tunnel
