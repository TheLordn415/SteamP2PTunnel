#pragma once

#include "steam_tunnel/version.hpp"

#include <steam/steam_api.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace steam_tunnel {

/** @brief Project metadata stored on one Steam Lobby. */
struct LobbyMetadata {
    std::string project_id{"steam-network-lobby"};
    std::string protocol_version{"1"};
    std::string application_version{steam_tunnel::application_version};
    std::string tunnel_type{"tcp"};
    std::uint64_t host_steam_id{};
    std::string session_status{"waiting"};
    std::string session_nonce;
    std::uint8_t max_clients{8};
    std::uint16_t steam_virtual_port{};
};

/** @brief Result of comparing untrusted Lobby metadata with expected values. */
struct MetadataValidationResult {
    bool valid{};
    std::string error;
};

/** @brief Semantic Lobby membership transition decoded from Steam callback flags. */
enum class LobbyMembershipChange : std::uint8_t {
    entered,
    left,
    disconnected,
    kicked,
    banned,
};

/** @brief One membership transition associated with the active Lobby. */
struct LobbyMembershipEvent {
    std::uint64_t lobby_id{};
    std::uint64_t steam_id{};
    LobbyMembershipChange change{LobbyMembershipChange::entered};
};

/** @brief Returns the stable diagnostic name of a membership transition. */
[[nodiscard]] std::string_view lobby_membership_change_name(LobbyMembershipChange change) noexcept;

/** @brief Decodes Steam membership flags with removal transitions taking priority. */
[[nodiscard]] std::optional<LobbyMembershipChange>
classify_lobby_membership_change(std::uint32_t state_change_flags) noexcept;

/** @brief Returns true when the transition removes a user from the Lobby. */
[[nodiscard]] bool is_lobby_departure(LobbyMembershipChange change) noexcept;

/** @brief Returns true when an event invalidates the local active Lobby. */
[[nodiscard]] bool invalidates_local_lobby(const LobbyMembershipEvent& event,
                                           std::uint64_t local_steam_id) noexcept;

/** @brief Result of checking the local member and expected owner of an active Lobby. */
enum class LobbyOwnershipStatus : std::uint8_t {
    valid,
    inactive,
    local_user_missing,
    owner_mismatch,
};

/** @brief Returns the stable diagnostic name of an ownership status. */
[[nodiscard]] std::string_view lobby_ownership_status_name(LobbyOwnershipStatus status) noexcept;

/** @brief Validates local membership and the expected owner against a Lobby snapshot. */
[[nodiscard]] LobbyOwnershipStatus
evaluate_lobby_ownership(std::uint64_t lobby_id, std::uint64_t local_steam_id,
                         std::uint64_t expected_owner_id, std::uint64_t actual_owner_id,
                         std::span<const std::uint64_t> members) noexcept;

/**
 * @brief Validates project identity, compatibility, nonce, owner, and capacity metadata.
 * @param actual Metadata read from the Lobby.
 * @param expected Locally expected metadata.
 * @return Validation result with a diagnostic error on failure.
 */
[[nodiscard]] MetadataValidationResult validate_lobby_metadata(const LobbyMetadata& actual,
                                                               const LobbyMetadata& expected);

/** @brief Encodes an owner-authorized request for one member to leave the Lobby. */
[[nodiscard]] std::string make_lobby_kick_message(std::uint64_t steam_id);

/** @brief Parses a strict versioned Lobby kick control message. */
[[nodiscard]] std::optional<std::uint64_t> parse_lobby_kick_message(std::string_view message);

/** @brief Reports invalid Lobby operations or Steam matchmaking failures. */
class LobbyError final : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

/** @brief Owns creation, joining, validation, and membership checks for one Lobby. */
class LobbyManager final {
  public:
    using CompletionHandler = std::function<void(std::uint64_t, std::string)>;
    using MembershipHandler = std::function<void(const LobbyMembershipEvent&)>;
    using KickHandler = std::function<void(std::uint64_t)>;

    LobbyManager();
    ~LobbyManager();

    LobbyManager(const LobbyManager&) = delete;
    LobbyManager& operator=(const LobbyManager&) = delete;
    LobbyManager(LobbyManager&&) = delete;
    LobbyManager& operator=(LobbyManager&&) = delete;

    /** @brief Creates and populates a FriendsOnly or Private Lobby. */
    void create_lobby(const LobbyMetadata& metadata, CompletionHandler handler,
                      std::string_view visibility = "friends_only");

    /** @brief Joins a Lobby by its numeric Steam ID. */
    void join_lobby(std::uint64_t lobby_id, CompletionHandler handler);

    /** @brief Leaves the current Lobby if present. */
    void leave_lobby() noexcept;

    /** @brief Returns whether a create or join result is still outstanding. */
    [[nodiscard]] bool busy() const noexcept;

    /** @brief Opens the Steam Overlay invitation dialog for the current Lobby. */
    [[nodiscard]] bool invite_friends() const;
    /** @brief Asks Steam to send an invitation to an individual user from this lobby. */
    [[nodiscard]] bool invite_friend(std::uint64_t steam_id) const;

    /** @brief Returns all current Lobby member SteamIDs. */
    [[nodiscard]] std::vector<std::uint64_t> members() const;

    /** @brief Checks whether a SteamID is a member of the active Lobby. */
    [[nodiscard]] bool is_member(std::uint64_t steam_id) const;

    /** @brief Returns the active Lobby owner SteamID, or zero if no Lobby is active. */
    [[nodiscard]] std::uint64_t owner_id() const;

    /** @brief Returns the active Lobby ID, or zero if none is active. */
    [[nodiscard]] std::uint64_t lobby_id() const noexcept;

    /** @brief Reads the complete project metadata from the active Lobby. */
    [[nodiscard]] LobbyMetadata metadata() const;

    /** @brief Updates session_status on the active Lobby. */
    [[nodiscard]] bool set_session_status(const std::string& status) const;

    /** @brief Installs a handler for Lobby member enter and leave notifications. */
    void set_membership_handler(MembershipHandler handler);

    /** @brief Sends an owner-authorized leave request to one current Lobby member. */
    [[nodiscard]] bool request_member_leave(std::uint64_t steam_id) const;

    /** @brief Installs a handler invoked when the owner requests this client to leave. */
    void set_kick_handler(KickHandler handler);

  private:
    void on_lobby_created(LobbyCreated_t* event, bool io_failure);
    void on_lobby_entered(LobbyEnter_t* event, bool io_failure);
    void on_lobby_chat_updated(LobbyChatUpdate_t* event);
    void on_lobby_chat_message(LobbyChatMsg_t* event);
    [[nodiscard]] bool write_metadata(const LobbyMetadata& metadata) const;

    std::uint64_t lobby_id_{};
    bool pending_cancelled_{};
    std::optional<LobbyMetadata> pending_metadata_;
    CompletionHandler completion_handler_;
    MembershipHandler membership_handler_;
    KickHandler kick_handler_;
    CCallResult<LobbyManager, LobbyCreated_t> create_result_;
    CCallResult<LobbyManager, LobbyEnter_t> join_result_;
    CCallbackManual<LobbyManager, LobbyChatUpdate_t> chat_update_callback_;
    CCallbackManual<LobbyManager, LobbyChatMsg_t> chat_message_callback_;
};

} // namespace steam_tunnel
