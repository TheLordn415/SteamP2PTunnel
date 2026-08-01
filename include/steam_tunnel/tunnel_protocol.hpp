#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace steam_tunnel {

/** @brief Message kinds supported by tunnel protocol version 1. */
enum class FrameType : std::uint8_t {
    handshake_request = 1,
    handshake_response = 2,
    data = 3,
    close = 4,
    ping = 5,
    pong = 6,
    error = 7,
};

/** @brief Application semantic version encoded in the handshake. */
struct SemanticVersion {
    std::uint16_t major{};
    std::uint16_t minor{};
    std::uint16_t patch{};

    [[nodiscard]] bool operator==(const SemanticVersion&) const noexcept = default;
};

/** @brief Decoded tunnel frame. */
struct Frame {
    FrameType type{};
    std::uint32_t stream_id{};
    std::vector<std::byte> payload;
};

/** @brief Handshake request fields for opening one Minecraft stream. */
struct HandshakeRequest {
    SemanticVersion application_version;
    std::uint8_t tunnel_type{1};
    std::array<std::uint8_t, 16> session_nonce{};

    [[nodiscard]] bool operator==(const HandshakeRequest&) const noexcept = default;
};

/** @brief Handshake response fields returned by Host. */
struct HandshakeResponse {
    std::uint16_t result_code{};
    std::string message;

    [[nodiscard]] bool operator==(const HandshakeResponse&) const noexcept = default;
};

/** @brief Close message fields for one active stream. */
struct CloseMessage {
    std::uint16_t code{};
    std::string message;

    [[nodiscard]] bool operator==(const CloseMessage&) const noexcept = default;
};

/** @brief Error message fields for a stream or P2P connection. */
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

/** @brief Stateless serializer and validator for tunnel protocol version 1. */
class TunnelProtocol final {
  public:
    static constexpr std::uint8_t version = 1;
    static constexpr std::size_t header_size = 10;
    static constexpr std::size_t max_data_payload_size = 32 * 1024;
    static constexpr std::size_t max_incoming_payload_size = 64 * 1024;
    static constexpr std::size_t max_message_size = 1024;

    /** @brief Serializes a validated frame into the wire representation. */
    [[nodiscard]] static std::vector<std::byte> serialize(const Frame& frame);

    /** @brief Decodes and validates one complete wire frame. */
    [[nodiscard]] static Frame deserialize(std::span<const std::byte> bytes);

    /** @brief Creates a handshake request frame with stream ID zero. */
    [[nodiscard]] static Frame make_handshake_request(const HandshakeRequest& request);

    /** @brief Parses a validated handshake request frame. */
    [[nodiscard]] static HandshakeRequest parse_handshake_request(const Frame& frame);

    /** @brief Creates a handshake response frame. */
    [[nodiscard]] static Frame make_handshake_response(std::uint32_t stream_id,
                                                       const HandshakeResponse& response);

    /** @brief Parses a validated handshake response frame. */
    [[nodiscard]] static HandshakeResponse parse_handshake_response(const Frame& frame);

    /** @brief Creates a close frame for an active stream. */
    [[nodiscard]] static Frame make_close(std::uint32_t stream_id, const CloseMessage& message);

    /** @brief Parses a validated close frame. */
    [[nodiscard]] static CloseMessage parse_close(const Frame& frame);

    /** @brief Creates a connection-level heartbeat frame. */
    [[nodiscard]] static Frame make_heartbeat(FrameType type, std::uint64_t token);

    /** @brief Parses a Ping or Pong token. */
    [[nodiscard]] static std::uint64_t parse_heartbeat(const Frame& frame);

    /** @brief Creates an error frame for a connection or stream. */
    [[nodiscard]] static Frame make_error(std::uint32_t stream_id, const ErrorMessage& message);

    /** @brief Parses a validated error frame. */
    [[nodiscard]] static ErrorMessage parse_error(const Frame& frame);

  private:
    static void validate(const Frame& frame);
};

} // namespace steam_tunnel
