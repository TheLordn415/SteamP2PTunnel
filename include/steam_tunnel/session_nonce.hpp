#pragma once

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace steam_tunnel {

using SessionNonce = std::array<std::uint8_t, 16>;

/** @brief Reports secure random generation or nonce decoding failures. */
class SessionNonceError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Generates a cryptographically secure 128-bit session nonce. */
[[nodiscard]] SessionNonce generate_session_nonce();

/** @brief Encodes a nonce as 32 lowercase hexadecimal characters. */
[[nodiscard]] std::string encode_session_nonce(const SessionNonce& nonce);

/** @brief Decodes exactly 32 hexadecimal characters into a session nonce. */
[[nodiscard]] SessionNonce decode_session_nonce(std::string_view encoded);

} // namespace steam_tunnel
