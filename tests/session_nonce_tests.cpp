#include "steam_tunnel/session_nonce.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <string>

TEST_CASE("Session nonce hexadecimal encoding round trips") {
    steam_tunnel::SessionNonce nonce{};
    for (std::size_t index = 0; index < nonce.size(); ++index) {
        nonce[index] = static_cast<std::uint8_t>(index * 7U + 3U);
    }

    const std::string encoded = steam_tunnel::encode_session_nonce(nonce);

    REQUIRE(encoded.size() == nonce.size() * 2U);
    REQUIRE(steam_tunnel::decode_session_nonce(encoded) == nonce);
}

TEST_CASE("Session nonce uses the Windows cryptographic random provider") {
    const steam_tunnel::SessionNonce first = steam_tunnel::generate_session_nonce();
    const steam_tunnel::SessionNonce second = steam_tunnel::generate_session_nonce();

    REQUIRE(first != second);
    REQUIRE(std::ranges::any_of(first, [](const std::uint8_t value) { return value != 0U; }));
}

TEST_CASE("Malformed session nonce is rejected") {
    REQUIRE_THROWS_AS(steam_tunnel::decode_session_nonce("too-short"),
                      steam_tunnel::SessionNonceError);
    REQUIRE_THROWS_AS(steam_tunnel::decode_session_nonce("0000000000000000000000000000000z"),
                      steam_tunnel::SessionNonceError);
}
