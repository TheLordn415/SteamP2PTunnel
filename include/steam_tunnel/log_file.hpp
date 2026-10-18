#pragma once

#include <spdlog/common.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Stable, localizable failure code for log access or export. */
class LogError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief An open log file with a fixed export boundary; later appends are excluded. */
class LogSnapshot final {
  public:
    explicit LogSnapshot(const std::filesystem::path& path);
    [[nodiscard]] std::uint64_t size() const noexcept;
    [[nodiscard]] const std::string& identity() const noexcept;
    [[nodiscard]] std::string filename() const;
    [[nodiscard]] std::string read(std::uint64_t offset, std::size_t count) const;
    [[nodiscard]] std::string read_all() const;
    /** @brief Copies the complete snapshot atomically; rejects the source and its hard links. */
    void save(const std::filesystem::path& destination, std::stop_token stop = {}) const;

  private:
    class Impl;
    std::shared_ptr<Impl> impl_;
};

/** @brief A bounded increment for the browser, with an opaque continuation cursor. */
struct LogChunk {
    std::string filename;
    std::string text;
    std::string next_cursor;
    bool reset{};
    bool truncated{};
};

/** @brief Owns an append-only spdlog sink and synchronized readers of its active file. */
class LogFile final {
  public:
    explicit LogFile(const std::filesystem::path& path);
    [[nodiscard]] spdlog::sink_ptr sink() const;
    [[nodiscard]] LogSnapshot snapshot() const;
    [[nodiscard]] LogChunk read(std::string_view cursor = {}) const;

  private:
    class Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace steam_tunnel
