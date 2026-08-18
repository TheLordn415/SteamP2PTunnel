#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace steam_tunnel {

/** @brief Describes whether a repeated event should be emitted and how many repeats were hidden. */
struct ThrottleDecision {
    bool emit{};
    std::uint64_t suppressed_count{};
};

/** @brief Limits identical events independently using a monotonic clock. */
class RepeatedEventThrottle final {
  public:
    /**
     * @brief Creates a non-thread-safe per-owner event throttle.
     * @param interval Minimum duration between emitted events with the same key.
     * @throws std::invalid_argument when interval is not positive.
     */
    explicit RepeatedEventThrottle(std::chrono::steady_clock::duration interval);

    /**
     * @brief Observes one event key at a caller-supplied monotonic timestamp.
     * @return An immediate decision and the repeats suppressed since the previous emission.
     * @note Calls for one instance must be externally serialized.
     */
    [[nodiscard]] ThrottleDecision
    observe(std::string_view key,
            std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

  private:
    struct Entry {
        std::chrono::steady_clock::time_point last_emitted;
        std::uint64_t suppressed_count{};
    };

    std::chrono::steady_clock::duration interval_;
    std::unordered_map<std::string, Entry> entries_;
};

} // namespace steam_tunnel
