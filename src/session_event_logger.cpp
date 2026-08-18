#include "steam_tunnel/session_event_logger.hpp"

#include <spdlog/spdlog.h>

#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

std::string_view session_state_name(const SessionState state) noexcept {
    switch (state) {
    case SessionState::waiting:
        return "waiting";
    case SessionState::handshaking:
        return "handshaking";
    case SessionState::active:
        return "active";
    case SessionState::stopped:
        return "stopped";
    }
    return "unknown";
}

} // namespace

SessionEventLogger::SessionEventLogger(std::string peer_label,
                                       const std::chrono::steady_clock::duration udp_error_interval)
    : peer_label_{std::move(peer_label)}, udp_error_throttle_{udp_error_interval} {}

void SessionEventLogger::log(const SessionState state, const SessionEventKind event_kind,
                             const std::string_view reason,
                             const std::chrono::steady_clock::time_point now) {
    if (event_kind == SessionEventKind::udp_to_steam ||
        event_kind == SessionEventKind::udp_to_local) {
        if (spdlog::should_log(spdlog::level::trace)) {
            spdlog::trace("Session {} state {}: {}", peer_label_, session_state_name(state),
                          reason);
        }
        return;
    }

    if (event_kind == SessionEventKind::udp_runtime_error) {
        const ThrottleDecision decision = udp_error_throttle_.observe(reason, now);
        if (!decision.emit) {
            return;
        }
        if (decision.suppressed_count == 0U) {
            spdlog::warn("Session {} state {}: {}", peer_label_, session_state_name(state), reason);
        } else {
            spdlog::warn("Session {} state {}: {} ({} identical messages suppressed)", peer_label_,
                         session_state_name(state), reason, decision.suppressed_count);
        }
        return;
    }

    spdlog::info("Session {} state {}: {}", peer_label_, session_state_name(state), reason);
}

} // namespace steam_tunnel
