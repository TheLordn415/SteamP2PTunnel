#pragma once

#include "steam_tunnel/config.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Message kinds supported by tunnel protocol version 2. */
enum class FrameType : std::uint8_t {
    session_open = 1,
    session_open_response = 2,
    tcp_data = 3,
    tcp_close = 4,
    ping = 5,
    pong = 6,
    error = 7,
    tcp_open = 8,
    tcp_open_response = 9,
    udp_datagram = 10,
};

/** @brief Application semantic version encoded in the session handshake. */
struct SemanticVersion {
    std::uint16_t major{};
    std::uint16_t minor{};
    std::uint16_t patch{};

    [[nodiscard]] bool operator==(const SemanticVersion&) const noexcept = default;
};

/** @brief Decoded tunnel frame. */
struct Frame {
    FrameType type{};
    std::uint32_t channel_id{};
    std::vector<std::byte> payload;
};

/** @brief Identity fields exchanged when opening one peer session. */
struct SessionOpenRequest {
    SemanticVersion application_version;
    ConnectionType connection_type{ConnectionType::tcp};
    std::array<std::uint8_t, 16> session_nonce{};

    [[nodiscard]] bool operator==(const SessionOpenRequest&) const noexcept = default;
};

/** @brief Result payload used by session and TCP open responses. */
struct ResultMessage {
    std::uint16_t result_code{};
    std::string message;

    [[nodiscard]] bool operator==(const ResultMessage&) const noexcept = default;
};

/** @brief Close message fields for one active TCP channel. */
struct CloseMessage {
    std::uint16_t code{};
    std::string message;

    [[nodiscard]] bool operator==(const CloseMessage&) const noexcept = default;
};

/** @brief Error message fields for a channel or P2P connection. */
struct ErrorMessage {
    std::uint16_t code{};
    std::string message;

    [[nodiscard]] bool operator==(const ErrorMessage&) const noexcept = default;
};

/** @brief Reports malformed or unsupported protocol data. */
class ProtocolError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Stateless serializer and validator for tunnel protocol version 2. */
class TunnelProtocol final {
  public:
    static constexpr std::uint8_t version = 2;
    static constexpr std::size_t header_size = 10;
    static constexpr std::size_t max_tcp_data_payload_size = 32U * 1024U;
    static constexpr std::size_t max_udp_datagram_payload_size = 65'507U;
    static constexpr std::size_t max_incoming_payload_size = 64U * 1024U;
    static constexpr std::size_t max_message_size = 1024U;
    static constexpr std::uint32_t udp_channel_id = 1U;

    [[nodiscard]] static std::vector<std::byte> serialize(const Frame& frame);
    [[nodiscard]] static Frame deserialize(std::span<const std::byte> bytes);
    [[nodiscard]] static Frame make_session_open(const SessionOpenRequest& request);
    [[nodiscard]] static SessionOpenRequest parse_session_open(const Frame& frame);
    [[nodiscard]] static Frame make_result(FrameType type, std::uint32_t channel_id,
                                           const ResultMessage& result);
    [[nodiscard]] static ResultMessage parse_result(const Frame& frame);
    [[nodiscard]] static Frame make_tcp_open(std::uint32_t channel_id);
    [[nodiscard]] static Frame make_tcp_close(std::uint32_t channel_id,
                                              const CloseMessage& message);
    [[nodiscard]] static CloseMessage parse_tcp_close(const Frame& frame);
    [[nodiscard]] static Frame make_heartbeat(FrameType type, std::uint64_t token);
    [[nodiscard]] static std::uint64_t parse_heartbeat(const Frame& frame);
    [[nodiscard]] static Frame make_error(std::uint32_t channel_id,
                                          const ErrorMessage& message);
    [[nodiscard]] static ErrorMessage parse_error(const Frame& frame);

  private:
    static void validate(const Frame& frame);
};

} // namespace steam_tunnel
