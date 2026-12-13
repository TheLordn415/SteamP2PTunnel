#include "steam_tunnel/lobby_invitations.hpp"

namespace steam_tunnel {

void LobbyInvitations::begin_lobby(const std::uint64_t id) {
    if (lobby_id_ != id) {
        lobby_id_ = id;
        sent_.clear();
    }
}

InviteClock::time_point LobbyInvitations::invite_again_at(const std::uint64_t friend_id) const {
    const auto it = sent_.find(friend_id);
    return it == sent_.end() ? InviteClock::time_point{} : it->second;
}

std::string_view LobbyInvitations::send(const std::uint64_t lobby_id, const std::uint64_t friend_id,
                                        const bool is_friend, const bool is_member,
                                        const bool is_kicked, const InviteClock::time_point now,
                                        const std::function<bool()>& send_to_steam) {
    if (lobby_id == 0 || lobby_id != lobby_id_)
        return "friends_lobby_changed";
    if (!is_friend || friend_id == 0)
        return "friend_unavailable";
    if (is_kicked)
        return "friend_kicked";
    if (is_member)
        return "friend_in_lobby";
    if (invite_again_at(friend_id) > now)
        return "friend_invite_cooldown";
    std::erase_if(sent_, [now](const auto& item) { return item.second <= now; });
    const auto entry = sent_.try_emplace(friend_id).first;
    if (!send_to_steam()) {
        sent_.erase(entry);
        return "friend_invite_failed";
    }
    entry->second = now + std::chrono::seconds{60};
    return {};
}

} // namespace steam_tunnel
