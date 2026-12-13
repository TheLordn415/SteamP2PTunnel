#pragma once

#include "steam_tunnel/lobby_invitations.hpp"

#include <steam/steam_api.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

namespace steam_tunnel {

/** @brief Reports Steam initialization or runtime validation failures. */
class SteamRuntimeError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Owns the process-wide Steamworks API lifetime and callback pump. */
class SteamRuntime final {
  public:
    using LobbyJoinHandler = std::function<void(std::uint64_t)>;

    /**
     * @brief Validates steam_appid.txt and initializes the Steamworks client API.
     * @param app_id_file Path to steam_appid.txt used by the direct-launch prototype.
     * @param expected_app_id Required Steam AppID, fixed to 480 by the project configuration.
     * @throws SteamRuntimeError if Steam is unavailable or the runtime identity is invalid.
     */
    explicit SteamRuntime(const std::filesystem::path& app_id_file,
                          std::uint32_t expected_app_id = 480);

    ~SteamRuntime();

    SteamRuntime(const SteamRuntime&) = delete;
    SteamRuntime& operator=(const SteamRuntime&) = delete;
    SteamRuntime(SteamRuntime&&) = delete;
    SteamRuntime& operator=(SteamRuntime&&) = delete;

    /** @brief Dispatches queued Steam callbacks on the calling thread. */
    void run_callbacks() const;

    /** @brief Returns the authenticated local SteamID. */
    [[nodiscard]] std::uint64_t current_user_id() const noexcept;

    /** @brief Returns the AppID reported by the initialized Steam runtime. */
    [[nodiscard]] std::uint32_t app_id() const noexcept;

    /** @brief Returns a sanitized Steam persona name, or "unknown" when unavailable. */
    [[nodiscard]] std::string persona_name(std::uint64_t steam_id) const;

    /** @brief Enumerates regular Steam friends using cached persona data. Main thread only. */
    [[nodiscard]] std::vector<SteamFriend> friends() const;

    /** @brief Reads the cached 32 px RGBA avatar for a regular friend. Main thread only. */
    [[nodiscard]] std::shared_ptr<const FriendAvatar> friend_avatar(std::uint64_t steam_id) const;

    [[nodiscard]] bool is_friend(std::uint64_t steam_id) const;
    [[nodiscard]] bool logged_on() const;

    /** @brief Formats a Steam user as "SteamID (persona name)" for diagnostics. */
    [[nodiscard]] std::string user_label(std::uint64_t steam_id) const;

    /** @brief Installs the handler used for Steam Overlay Lobby invitations. */
    void set_lobby_join_handler(LobbyJoinHandler handler);

  private:
    void on_lobby_join_requested(GameLobbyJoinRequested_t* event);
    void on_rich_join_requested(GameRichPresenceJoinRequested_t* event);
    static void validate_app_id_file(const std::filesystem::path& path,
                                     std::uint32_t expected_app_id);

    bool initialized_{false};
    std::uint32_t app_id_{};
    std::uint64_t current_user_id_{};
    LobbyJoinHandler lobby_join_handler_;
    CCallbackManual<SteamRuntime, GameLobbyJoinRequested_t> lobby_join_callback_;
    CCallbackManual<SteamRuntime, GameRichPresenceJoinRequested_t> rich_join_callback_;
};

} // namespace steam_tunnel
