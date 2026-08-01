#include "steam_tunnel/tunnel_protocol.hpp"

#include <algorithm>
#include <limits>

namespace steam_tunnel {
namespace {

using Bytes = std::vector<std::byte>;

void append_u16(Bytes& output, const std::uint16_t value) {
    output.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    output.push_back(static_cast<std::byte>(value & 0xFFU));
}

void append_u32(Bytes& output, const std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        output.push_back(static_cast<std::byte>((value >> static_cast<unsigned>(shift)) & 0xFFU));
    }
}

void append_u64(Bytes& output, const std::uint64_t value) {
    for (int shift = 56; shift >= 0; shift -= 8) {
        output.push_back(static_cast<std::byte>((value >> static_cast<unsigned>(shift)) & 0xFFU));
    }
}

std::uint16_t read_u16(const std::span<const std::byte> input, const std::size_t offset) {
    return static_cast<std::uint16_t>((std::to_integer<std::uint16_t>(input[offset]) << 8U) |
                                      std::to_integer<std::uint16_t>(input[offset + 1U]));
}

std::uint32_t read_u32(const std::span<const std::byte> input, const std::size_t offset) {
    std::uint32_t value{};
    for (std::size_t index = 0; index < 4U; ++index) {
        value = (value << 8U) | std::to_integer<std::uint32_t>(input[offset + index]);
    }
    return value;
}

std::uint64_t read_u64(const std::span<const std::byte> input, const std::size_t offset) {
    std::uint64_t value{};
    for (std::size_t index = 0; index < 8U; ++index) {
        value = (value << 8U) | std::to_integer<std::uint64_t>(input[offset + index]);
    }
    return value;
}

bool valid_utf8(const std::string& text) {
    std::size_t index{};
    while (index < text.size()) {
        const auto first = static_cast<unsigned char>(text[index]);
        std::size_t continuation_count{};
        std::uint32_t code_point{};
        if (first <= 0x7FU) {
            ++index;
            continue;
        }
        if ((first & 0xE0U) == 0xC0U) {
            continuation_count = 1;
            code_point = first & 0x1FU;
        } else if ((first & 0xF0U) == 0xE0U) {
            continuation_count = 2;
            code_point = first & 0x0FU;
        } else if ((first & 0xF8U) == 0xF0U) {
            continuation_count = 3;
            code_point = first & 0x07U;
        } else {
            return false;
        }
        if (index + continuation_count >= text.size()) {
            return false;
        }
        for (std::size_t continuation = 1; continuation <= continuation_count; ++continuation) {
            const auto next = static_cast<unsigned char>(text[index + continuation]);
            if ((next & 0xC0U) != 0x80U) {
                return false;
            }
            code_point = (code_point << 6U) | (next & 0x3FU);
        }
        if ((continuation_count == 1 && code_point < 0x80U) ||
            (continuation_count == 2 && code_point < 0x800U) ||
            (continuation_count == 3 && code_point < 0x10000U) || code_point > 0x10FFFFU ||
            (code_point >= 0xD800U && code_point <= 0xDFFFU)) {
            return false;
        }
        index += continuation_count + 1U;
    }
    return true;
}

Bytes encode_text_message(const std::uint16_t code, const std::string& message) {
    if (message.size() > TunnelProtocol::max_message_size ||
        message.size() > std::numeric_limits<std::uint16_t>::max()) {
        throw ProtocolError("Protocol message is too long");
    }
    if (!valid_utf8(message)) {
        throw ProtocolError("Protocol message is not valid UTF-8");
    }

    Bytes payload;
    payload.reserve(4U + message.size());
    append_u16(payload, code);
    append_u16(payload, static_cast<std::uint16_t>(message.size()));
    for (const char character : message) {
        payload.push_back(static_cast<std::byte>(static_cast<unsigned char>(character)));
    }
    return payload;
}

std::pair<std::uint16_t, std::string> decode_text_message(const Frame& frame) {
    if (frame.payload.size() < 4U) {
        throw ProtocolError("Text message payload is truncated");
    }
    const std::span<const std::byte> payload{frame.payload};
    const std::uint16_t code = read_u16(payload, 0U);
    const std::size_t size = read_u16(payload, 2U);
    if (size > TunnelProtocol::max_message_size || frame.payload.size() != 4U + size) {
        throw ProtocolError("Text message length is invalid");
    }

    std::string message;
    message.reserve(size);
    for (std::size_t index = 0; index < size; ++index) {
        message.push_back(static_cast<char>(std::to_integer<unsigned char>(payload[4U + index])));
    }
    if (!valid_utf8(message)) {
        throw ProtocolError("Text message is not valid UTF-8");
    }
    return {code, std::move(message)};
}

FrameType decode_type(const std::byte raw) {
    const auto value = std::to_integer<std::uint8_t>(raw);
    if (value < static_cast<std::uint8_t>(FrameType::handshake_request) ||
        value > static_cast<std::uint8_t>(FrameType::error)) {
        throw ProtocolError("Unknown frame type");
    }
    return static_cast<FrameType>(value);
}

} // namespace

std::vector<std::byte> TunnelProtocol::serialize(const Frame& frame) {
    validate(frame);

    Bytes output;
    output.reserve(header_size + frame.payload.size());
    output.push_back(static_cast<std::byte>(version));
    output.push_back(static_cast<std::byte>(frame.type));
    append_u32(output, frame.stream_id);
    append_u32(output, static_cast<std::uint32_t>(frame.payload.size()));
    output.insert(output.end(), frame.payload.begin(), frame.payload.end());
    return output;
}

Frame TunnelProtocol::deserialize(const std::span<const std::byte> bytes) {
    if (bytes.size() < header_size) {
        throw ProtocolError("Frame header is truncated");
    }
    if (std::to_integer<std::uint8_t>(bytes[0]) != version) {
        throw ProtocolError("Unsupported protocol version");
    }

    const std::uint32_t payload_size = read_u32(bytes, 6U);
    if (payload_size > max_incoming_payload_size) {
        throw ProtocolError("Incoming payload exceeds the hard limit");
    }
    if (bytes.size() != header_size + payload_size) {
        throw ProtocolError("Frame size does not match its header");
    }

    Frame frame{
        .type = decode_type(bytes[1]),
        .stream_id = read_u32(bytes, 2U),
        .payload = Bytes{bytes.begin() + static_cast<std::ptrdiff_t>(header_size), bytes.end()},
    };
    validate(frame);
    return frame;
}

Frame TunnelProtocol::make_handshake_request(const HandshakeRequest& request) {
    Bytes payload;
    payload.reserve(23U);
    append_u16(payload, request.application_version.major);
    append_u16(payload, request.application_version.minor);
    append_u16(payload, request.application_version.patch);
    payload.push_back(static_cast<std::byte>(request.tunnel_type));
    for (const std::uint8_t value : request.session_nonce) {
        payload.push_back(static_cast<std::byte>(value));
    }
    return Frame{
        .type = FrameType::handshake_request, .stream_id = 0, .payload = std::move(payload)};
}

HandshakeRequest TunnelProtocol::parse_handshake_request(const Frame& frame) {
    if (frame.type != FrameType::handshake_request || frame.stream_id != 0 ||
        frame.payload.size() != 23U) {
        throw ProtocolError("Invalid handshake request");
    }
    const std::span<const std::byte> payload{frame.payload};
    HandshakeRequest request{
        .application_version = {read_u16(payload, 0U), read_u16(payload, 2U),
                                read_u16(payload, 4U)},
        .tunnel_type = std::to_integer<std::uint8_t>(payload[6]),
    };
    std::transform(payload.begin() + 7, payload.end(), request.session_nonce.begin(),
                   [](const std::byte value) { return std::to_integer<std::uint8_t>(value); });
    return request;
}

Frame TunnelProtocol::make_handshake_response(const std::uint32_t stream_id,
                                              const HandshakeResponse& response) {
    if ((response.result_code == 0U) != (stream_id != 0U)) {
        throw ProtocolError("Handshake result and stream ID are inconsistent");
    }
    return Frame{
        .type = FrameType::handshake_response,
        .stream_id = stream_id,
        .payload = encode_text_message(response.result_code, response.message),
    };
}

HandshakeResponse TunnelProtocol::parse_handshake_response(const Frame& frame) {
    if (frame.type != FrameType::handshake_response) {
        throw ProtocolError("Expected a handshake response");
    }
    auto [code, message] = decode_text_message(frame);
    if ((code == 0U) != (frame.stream_id != 0U)) {
        throw ProtocolError("Handshake result and stream ID are inconsistent");
    }
    return {.result_code = code, .message = std::move(message)};
}

Frame TunnelProtocol::make_close(const std::uint32_t stream_id, const CloseMessage& message) {
    if (stream_id == 0U) {
        throw ProtocolError("Close requires a nonzero stream ID");
    }
    return Frame{
        .type = FrameType::close,
        .stream_id = stream_id,
        .payload = encode_text_message(message.code, message.message),
    };
}

CloseMessage TunnelProtocol::parse_close(const Frame& frame) {
    if (frame.type != FrameType::close || frame.stream_id == 0U) {
        throw ProtocolError("Expected a stream close frame");
    }
    auto [code, message] = decode_text_message(frame);
    return {.code = code, .message = std::move(message)};
}

Frame TunnelProtocol::make_heartbeat(const FrameType type, const std::uint64_t token) {
    if (type != FrameType::ping && type != FrameType::pong) {
        throw ProtocolError("Heartbeat type must be Ping or Pong");
    }
    Bytes payload;
    payload.reserve(8U);
    append_u64(payload, token);
    return Frame{.type = type, .stream_id = 0, .payload = std::move(payload)};
}

std::uint64_t TunnelProtocol::parse_heartbeat(const Frame& frame) {
    if ((frame.type != FrameType::ping && frame.type != FrameType::pong) || frame.stream_id != 0U ||
        frame.payload.size() != 8U) {
        throw ProtocolError("Invalid heartbeat frame");
    }
    return read_u64(frame.payload, 0U);
}

Frame TunnelProtocol::make_error(const std::uint32_t stream_id, const ErrorMessage& message) {
    return Frame{
        .type = FrameType::error,
        .stream_id = stream_id,
        .payload = encode_text_message(message.code, message.message),
    };
}

ErrorMessage TunnelProtocol::parse_error(const Frame& frame) {
    if (frame.type != FrameType::error) {
        throw ProtocolError("Expected an error frame");
    }
    auto [code, message] = decode_text_message(frame);
    return {.code = code, .message = std::move(message)};
}

void TunnelProtocol::validate(const Frame& frame) {
    if (frame.payload.size() > max_incoming_payload_size) {
        throw ProtocolError("Payload exceeds the hard limit");
    }
    switch (frame.type) {
    case FrameType::handshake_request:
        static_cast<void>(parse_handshake_request(frame));
        break;
    case FrameType::handshake_response:
        static_cast<void>(parse_handshake_response(frame));
        break;
    case FrameType::data:
        if (frame.stream_id == 0U || frame.payload.empty() ||
            frame.payload.size() > max_data_payload_size) {
            throw ProtocolError("Invalid data frame");
        }
        break;
    case FrameType::close:
        static_cast<void>(parse_close(frame));
        break;
    case FrameType::ping:
    case FrameType::pong:
        static_cast<void>(parse_heartbeat(frame));
        break;
    case FrameType::error:
        static_cast<void>(parse_error(frame));
        break;
    default:
        throw ProtocolError("Unknown frame type");
    }
}

} // namespace steam_tunnel
