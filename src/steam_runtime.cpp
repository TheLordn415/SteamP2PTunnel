#include "steam_tunnel/steam_runtime.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

std::string sanitize_persona_name(const char* value) {
    if (value == nullptr || *value == '\0') {
        return "unknown";
    }

    std::string result{value};
    for (char& character : result) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20U || byte == 0x7FU) {
            character = '?';
        }
    }
    return result.empty() || result == "[unknown]" ? "unknown" : result;
}

} // namespace

SteamRuntime::SteamRuntime(const std::filesystem::path& app_id_file,
                           const std::uint32_t expected_app_id) {
    validate_app_id_file(app_id_file, expected_app_id);
    if (!SteamAPI_Init()) {
        throw SteamRuntimeError(
            "SteamAPI_Init failed. Ensure Steam is running and the user is signed in.");
    }

    initialized_ = true;
    try {
        if (SteamUtils() == nullptr || SteamUser() == nullptr || SteamFriends() == nullptr ||
            SteamNetworkingSockets() == nullptr || SteamNetworkingUtils() == nullptr) {
            throw SteamRuntimeError("Steamworks returned an unavailable required interface");
        }
        app_id_ = SteamUtils()->GetAppID();
        if (app_id_ != expected_app_id) {
            throw SteamRuntimeError("Steam runtime AppID does not match steam_appid.txt");
        }
        if (!SteamUser()->BLoggedOn()) {
            throw SteamRuntimeError("Steam user is not logged on");
        }
        current_user_id_ = SteamUser()->GetSteamID().ConvertToUint64();
        if (current_user_id_ == 0U) {
            throw SteamRuntimeError("Steam returned an invalid local SteamID");
        }

        SteamNetworkingUtils()->InitRelayNetworkAccess();
        lobby_join_callback_.Register(this, &SteamRuntime::on_lobby_join_requested);
        rich_join_callback_.Register(this, &SteamRuntime::on_rich_join_requested);
    } catch (...) {
        SteamAPI_Shutdown();
        initialized_ = false;
        throw;
    }
}

SteamRuntime::~SteamRuntime() {
    if (!initialized_) {
        return;
    }
    lobby_join_callback_.Unregister();
    rich_join_callback_.Unregister();
    SteamFriends()->ClearRichPresence();
    SteamAPI_Shutdown();
}

void SteamRuntime::run_callbacks() const {
    if (!initialized_) {
        throw SteamRuntimeError("Steamworks runtime is not initialized");
    }
    SteamAPI_RunCallbacks();
}

std::uint64_t SteamRuntime::current_user_id() const noexcept { return current_user_id_; }

std::uint32_t SteamRuntime::app_id() const noexcept { return app_id_; }

std::string SteamRuntime::persona_name(const std::uint64_t steam_id) const {
    if (steam_id == 0U || SteamFriends() == nullptr) {
        return "unknown";
    }
    if (steam_id == current_user_id_) {
        return sanitize_persona_name(SteamFriends()->GetPersonaName());
    }

    const CSteamID user{steam_id};
    SteamFriends()->RequestUserInformation(user, true);
    return sanitize_persona_name(SteamFriends()->GetFriendPersonaName(user));
}

std::string SteamRuntime::user_label(const std::uint64_t steam_id) const {
    return std::to_string(steam_id) + " (" + persona_name(steam_id) + ')';
}

std::vector<SteamFriend> SteamRuntime::friends() const {
    auto* const friends_api = SteamFriends();
    const int count = friends_api->GetFriendCount(k_EFriendFlagImmediate);
    if (count < 0)
        throw SteamRuntimeError("Steam friend list is unavailable");
    std::vector<SteamFriend> result;
    result.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        const auto id = friends_api->GetFriendByIndex(index, k_EFriendFlagImmediate);
        if (id.IsValid() && id.ConvertToUint64() != current_user_id_) {
            result.push_back({.steam_id = id.ConvertToUint64(),
                              .nickname = sanitize_persona_name(friends_api->GetFriendPersonaName(id)),
                              .online = friends_api->GetFriendPersonaState(id) != k_EPersonaStateOffline});
        }
    }
    return result;
}

std::shared_ptr<const FriendAvatar> SteamRuntime::friend_avatar(const std::uint64_t steam_id) const {
    const int image = SteamFriends()->GetSmallFriendAvatar(CSteamID{steam_id});
    uint32 width{}, height{};
    auto* const utils = SteamUtils();
    if (image <= 0 || !utils->GetImageSize(image, &width, &height) || width != friend_avatar_size ||
        height != friend_avatar_size)
        return {};
    auto pixels = std::make_shared<FriendAvatar>();
    if (!utils->GetImageRGBA(image, pixels->data(), static_cast<int>(pixels->size())))
        return {};
    return pixels;
}

bool SteamRuntime::is_friend(const std::uint64_t steam_id) const {
    const CSteamID id{steam_id};
    return id.IsValid() && steam_id != current_user_id_ &&
           SteamFriends()->HasFriend(id, k_EFriendFlagImmediate);
}

bool SteamRuntime::logged_on() const { return SteamUser()->BLoggedOn(); }

void SteamRuntime::set_lobby_join_handler(LobbyJoinHandler handler) {
    lobby_join_handler_ = std::move(handler);
}

void SteamRuntime::on_lobby_join_requested(GameLobbyJoinRequested_t* event) {
    if (event != nullptr && lobby_join_handler_) {
        lobby_join_handler_(event->m_steamIDLobby.ConvertToUint64());
    }
}

void SteamRuntime::validate_app_id_file(const std::filesystem::path& path,
                                        const std::uint32_t expected_app_id) {
    std::ifstream input{path, std::ios::binary};
    if (!input) {
        throw SteamRuntimeError("steam_appid.txt is missing or unreadable: " + path.string());
    }

    std::ostringstream contents;
    contents << input.rdbuf();
    const std::string contents_value = contents.str();
    const auto first = std::ranges::find_if_not(
        contents_value, [](const unsigned char character) { return std::isspace(character) != 0; });
    const auto last = std::ranges::find_if_not(
        contents_value.rbegin(), contents_value.rend(),
        [](const unsigned char character) { return std::isspace(character) != 0; });
    const std::string value =
        first == contents_value.end() ? std::string{} : std::string{first, last.base()};
    if (value != std::to_string(expected_app_id)) {
        throw SteamRuntimeError("steam_appid.txt must contain only the expected AppID");
    }
}

void SteamRuntime::on_rich_join_requested(GameRichPresenceJoinRequested_t* event) {
    if (!event || !lobby_join_handler_)
        return;
    std::string_view text{event->m_rgchConnect,
                          strnlen_s(event->m_rgchConnect, sizeof(event->m_rgchConnect))};
    constexpr std::string_view prefix = "+connect_lobby ";
    if (!text.starts_with(prefix))
        return;
    text.remove_prefix(prefix.size());
    std::uint64_t id{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), id);
    if (error == std::errc{} && end == text.data() + text.size() && id != 0U)
        lobby_join_handler_(id);
}

} // namespace steam_tunnel
