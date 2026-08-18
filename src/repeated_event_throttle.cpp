#include "steam_tunnel/repeated_event_throttle.hpp"

#include <stdexcept>

namespace steam_tunnel {

RepeatedEventThrottle::RepeatedEventThrottle(const std::chrono::steady_clock::duration interval)
    : interval_{interval} {
    if (interval_ <= std::chrono::steady_clock::duration::zero()) {
        throw std::invalid_argument("Repeated event throttle interval must be positive");
    }
}

ThrottleDecision RepeatedEventThrottle::observe(const std::string_view key,
                                                const std::chrono::steady_clock::time_point now) {
    const auto [iterator, inserted] = entries_.try_emplace(std::string{key}, Entry{now, 0U});
    if (inserted) {
        return {.emit = true, .suppressed_count = 0U};
    }

    Entry& entry = iterator->second;
    if (now - entry.last_emitted < interval_) {
        ++entry.suppressed_count;
        return {.emit = false, .suppressed_count = 0U};
    }

    const std::uint64_t suppressed_count = entry.suppressed_count;
    entry.last_emitted = now;
    entry.suppressed_count = 0U;
    return {.emit = true, .suppressed_count = suppressed_count};
}

} // namespace steam_tunnel
