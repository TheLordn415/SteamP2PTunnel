#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace steam_tunnel {

inline constexpr std::size_t friend_avatar_size = 32;
using FriendAvatar = std::array<unsigned char, friend_avatar_size * friend_avatar_size * 4>;
using InviteClock = std::chrono::steady_clock;

/** @brief One regular Steam friend in the current host's browser roster. */
struct SteamFriend {
    std::uint64_t steam_id{};
    std::string nickname;
    bool online{};
    std::shared_ptr<const FriendAvatar> avatar;
    InviteClock::time_point invite_again_at{};
};

/** @brief Read-only friend roster published separately from the application status. */
struct FriendListSnapshot {
    std::uint64_t lobby_id{};
    std::vector<SteamFriend> friends;
};

/** @brief Main-thread invitation policy with one cooldown per friend in the current lobby. */
class LobbyInvitations final {
  public:
    void begin_lobby(std::uint64_t id);
    [[nodiscard]] InviteClock::time_point invite_again_at(std::uint64_t friend_id) const;
    [[nodiscard]] std::string_view send(std::uint64_t lobby_id, std::uint64_t friend_id,
                                        bool is_friend, bool is_member, bool is_kicked,
                                        InviteClock::time_point now,
                                        const std::function<bool()>& send_to_steam);

  private:
    std::uint64_t lobby_id_{};
    std::unordered_map<std::uint64_t, InviteClock::time_point> sent_;
};

} // namespace steam_tunnel
