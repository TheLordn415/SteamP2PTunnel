#include "steam_tunnel/session_nonce.hpp"

#include <Windows.h>
#include <bcrypt.h>

#include <array>
#include <cstddef>

namespace steam_tunnel {
namespace {

std::uint8_t decode_nibble(const char character) {
    if (character >= '0' && character <= '9') {
        return static_cast<std::uint8_t>(character - '0');
    }
    if (character >= 'a' && character <= 'f') {
        return static_cast<std::uint8_t>(character - 'a' + 10);
    }
    if (character >= 'A' && character <= 'F') {
        return static_cast<std::uint8_t>(character - 'A' + 10);
    }
    throw SessionNonceError("Session nonce contains a non-hexadecimal character");
}

} // namespace

SessionNonce generate_session_nonce() {
    SessionNonce nonce{};
    const NTSTATUS status = BCryptGenRandom(nullptr, nonce.data(), static_cast<ULONG>(nonce.size()),
                                            BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (status < 0) {
        throw SessionNonceError("BCryptGenRandom failed to generate a session nonce");
    }
    return nonce;
}

std::string encode_session_nonce(const SessionNonce& nonce) {
    constexpr std::array<char, 16> digits{'0', '1', '2', '3', '4', '5', '6', '7',
                                          '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
    std::string result;
    result.resize(nonce.size() * 2U);
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        result[index * 2U] = digits[nonce[index] >> 4U];
        result[index * 2U + 1U] = digits[nonce[index] & 0x0FU];
    }
    return result;
}

SessionNonce decode_session_nonce(const std::string_view encoded) {
    if (encoded.size() != 32U) {
        throw SessionNonceError("Session nonce must contain exactly 32 hexadecimal characters");
    }
    SessionNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce[index] = static_cast<std::uint8_t>((decode_nibble(encoded[index * 2U]) << 4U) |
                                                 decode_nibble(encoded[index * 2U + 1U]));
    }
    return nonce;
}

} // namespace steam_tunnel
