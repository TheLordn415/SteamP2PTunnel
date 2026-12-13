#include "steam_tunnel/lobby_manager.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <limits>
#include <ranges>
#include <string_view>
#include <utility>

namespace steam_tunnel {
namespace {

constexpr std::string_view project_id_key = "project_id";
constexpr std::string_view protocol_version_key = "protocol_version";
constexpr std::string_view application_version_key = "application_version";
constexpr std::string_view tunnel_type_key = "tunnel_type";
constexpr std::string_view host_steam_id_key = "host_steam_id";
constexpr std::string_view session_status_key = "session_status";
constexpr std::string_view session_nonce_key = "session_nonce";
constexpr std::string_view max_clients_key = "max_clients";
constexpr std::string_view kick_message_prefix = "steam-network-lobby:kick:v1:";
constexpr std::size_t maximum_control_message_size = 128U;

std::string get_lobby_data(const CSteamID lobby, const std::string_view key) {
    const char* value = SteamMatchmaking()->GetLobbyData(lobby, key.data());
    return value == nullptr ? std::string{} : std::string{value};
}

template <typename Integer> Integer parse_integer(const std::string& text, const char* field) {
    Integer value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        throw LobbyError(std::string{"Invalid Lobby metadata field: "} + field);
    }
    return value;
}

} // namespace

std::string_view lobby_membership_change_name(const LobbyMembershipChange change) noexcept {
    switch (change) {
    case LobbyMembershipChange::entered:
        return "entered";
    case LobbyMembershipChange::left:
        return "left";
    case LobbyMembershipChange::disconnected:
        return "disconnected";
    case LobbyMembershipChange::kicked:
        return "kicked";
    case LobbyMembershipChange::banned:
        return "banned";
    }
    return "unknown";
}

std::optional<LobbyMembershipChange>
classify_lobby_membership_change(const std::uint32_t state_change_flags) noexcept {
    if ((state_change_flags & k_EChatMemberStateChangeBanned) != 0U) {
        return LobbyMembershipChange::banned;
    }
    if ((state_change_flags & k_EChatMemberStateChangeKicked) != 0U) {
        return LobbyMembershipChange::kicked;
    }
    if ((state_change_flags & k_EChatMemberStateChangeDisconnected) != 0U) {
        return LobbyMembershipChange::disconnected;
    }
    if ((state_change_flags & k_EChatMemberStateChangeLeft) != 0U) {
        return LobbyMembershipChange::left;
    }
    if ((state_change_flags & k_EChatMemberStateChangeEntered) != 0U) {
        return LobbyMembershipChange::entered;
    }
    return std::nullopt;
}

bool is_lobby_departure(const LobbyMembershipChange change) noexcept {
    return change != LobbyMembershipChange::entered;
}

bool invalidates_local_lobby(const LobbyMembershipEvent& event,
                             const std::uint64_t local_steam_id) noexcept {
    return local_steam_id != 0U && event.steam_id == local_steam_id &&
           is_lobby_departure(event.change);
}

std::string_view lobby_ownership_status_name(const LobbyOwnershipStatus status) noexcept {
    switch (status) {
    case LobbyOwnershipStatus::valid:
        return "valid";
    case LobbyOwnershipStatus::inactive:
        return "inactive";
    case LobbyOwnershipStatus::local_user_missing:
        return "local_user_missing";
    case LobbyOwnershipStatus::owner_mismatch:
        return "owner_mismatch";
    }
    return "unknown";
}

LobbyOwnershipStatus
evaluate_lobby_ownership(const std::uint64_t lobby_id, const std::uint64_t local_steam_id,
                         const std::uint64_t expected_owner_id, const std::uint64_t actual_owner_id,
                         const std::span<const std::uint64_t> members) noexcept {
    if (lobby_id == 0U || local_steam_id == 0U || expected_owner_id == 0U) {
        return LobbyOwnershipStatus::inactive;
    }
    if (std::ranges::find(members, local_steam_id) == members.end()) {
        return LobbyOwnershipStatus::local_user_missing;
    }
    if (actual_owner_id != expected_owner_id) {
        return LobbyOwnershipStatus::owner_mismatch;
    }
    return LobbyOwnershipStatus::valid;
}

std::string make_lobby_kick_message(const std::uint64_t steam_id) {
    if (steam_id == 0U) {
        throw std::invalid_argument("Kick target SteamID must be nonzero");
    }
    return std::string{kick_message_prefix} + std::to_string(steam_id);
}

std::optional<std::uint64_t> parse_lobby_kick_message(const std::string_view message) {
    if (!message.starts_with(kick_message_prefix)) {
        return std::nullopt;
    }
    const std::string_view id_text = message.substr(kick_message_prefix.size());
    if (id_text.empty()) {
        return std::nullopt;
    }
    std::uint64_t steam_id{};
    const auto [end, error] =
        std::from_chars(id_text.data(), id_text.data() + id_text.size(), steam_id);
    if (error != std::errc{} || end != id_text.data() + id_text.size() || steam_id == 0U) {
        return std::nullopt;
    }
    return steam_id;
}

MetadataValidationResult validate_lobby_metadata(const LobbyMetadata& actual,
                                                 const LobbyMetadata& expected) {
    if (actual.project_id != expected.project_id) {
        return {false, "Lobby project_id does not match"};
    }
    if (actual.protocol_version != expected.protocol_version) {
        return {false, "Lobby protocol_version is incompatible"};
    }
    if (actual.application_version != expected.application_version) {
        return {false, "Lobby application_version is incompatible"};
    }
    if ((actual.tunnel_type != "tcp" && actual.tunnel_type != "udp" &&
         actual.tunnel_type != "both") ||
        (!expected.tunnel_type.empty() && actual.tunnel_type != expected.tunnel_type)) {
        return {false, "Lobby tunnel_type is unsupported"};
    }
    if (actual.host_steam_id == 0U ||
        (expected.host_steam_id != 0U && actual.host_steam_id != expected.host_steam_id)) {
        return {false, "Lobby host_steam_id is invalid"};
    }
    const bool nonce_is_hex =
        actual.session_nonce.size() == 32U &&
        std::ranges::all_of(actual.session_nonce,
                            [](const unsigned char value) { return std::isxdigit(value) != 0; });
    if (!nonce_is_hex ||
        (!expected.session_nonce.empty() && actual.session_nonce != expected.session_nonce)) {
        return {false, "Lobby session_nonce is invalid"};
    }
    if (actual.max_clients == 0U || actual.max_clients > 8U ||
        (expected.max_clients != 0U && actual.max_clients != expected.max_clients)) {
        return {false, "Lobby max_clients is invalid"};
    }
    return {true, {}};
}

LobbyManager::LobbyManager() {
    if (SteamMatchmaking() == nullptr || SteamFriends() == nullptr || SteamUser() == nullptr) {
        throw LobbyError("Steam matchmaking interfaces are unavailable");
    }
    chat_update_callback_.Register(this, &LobbyManager::on_lobby_chat_updated);
    chat_message_callback_.Register(this, &LobbyManager::on_lobby_chat_message);
}

LobbyManager::~LobbyManager() {
    chat_message_callback_.Unregister();
    chat_update_callback_.Unregister();
    create_result_.Cancel();
    join_result_.Cancel();
    leave_lobby();
}

void LobbyManager::create_lobby(const LobbyMetadata& metadata, CompletionHandler handler,
                                const std::string_view visibility) {
    if (create_result_.IsActive() || join_result_.IsActive()) {
        throw LobbyError("A Lobby operation is already active");
    }
    if (metadata.max_clients == 0U || metadata.max_clients > 8U) {
        throw LobbyError("max_clients must be between 1 and 8");
    }

    if (visibility != "friends_only" && visibility != "private") {
        throw LobbyError("Unsupported Lobby visibility");
    }
    pending_metadata_ = metadata;
    pending_cancelled_ = false;
    completion_handler_ = std::move(handler);
    const SteamAPICall_t call = SteamMatchmaking()->CreateLobby(
        visibility == "private" ? k_ELobbyTypePrivate : k_ELobbyTypeFriendsOnly,
        static_cast<int>(metadata.max_clients) + 1);
    create_result_.Set(call, this, &LobbyManager::on_lobby_created);
}

void LobbyManager::join_lobby(const std::uint64_t lobby_id, CompletionHandler handler) {
    if (lobby_id == 0U) {
        throw LobbyError("Lobby ID must be nonzero");
    }
    if (create_result_.IsActive() || join_result_.IsActive()) {
        throw LobbyError("A Lobby operation is already active");
    }

    completion_handler_ = std::move(handler);
    const SteamAPICall_t call = SteamMatchmaking()->JoinLobby(CSteamID{lobby_id});
    pending_cancelled_ = false;
    join_result_.Set(call, this, &LobbyManager::on_lobby_entered);
}

void LobbyManager::leave_lobby() noexcept {
    pending_cancelled_ = busy();
    if (lobby_id_ != 0U && SteamMatchmaking() != nullptr) {
        SteamMatchmaking()->LeaveLobby(CSteamID{lobby_id_});
    }
    lobby_id_ = 0U;
}

bool LobbyManager::busy() const noexcept {
    return create_result_.IsActive() || join_result_.IsActive();
}

bool LobbyManager::invite_friends() const {
    if (lobby_id_ == 0U || SteamFriends() == nullptr) {
        return false;
    }
    SteamFriends()->ActivateGameOverlayInviteDialog(CSteamID{lobby_id_});
    return true;
}

bool LobbyManager::invite_friend(const std::uint64_t steam_id) const {
    return lobby_id_ != 0U &&
           SteamMatchmaking()->InviteUserToLobby(CSteamID{lobby_id_}, CSteamID{steam_id});
}

std::vector<std::uint64_t> LobbyManager::members() const {
    std::vector<std::uint64_t> result;
    if (lobby_id_ == 0U) {
        return result;
    }
    const CSteamID lobby{lobby_id_};
    const int count = SteamMatchmaking()->GetNumLobbyMembers(lobby);
    if (count <= 0) {
        return result;
    }
    result.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        result.push_back(SteamMatchmaking()->GetLobbyMemberByIndex(lobby, index).ConvertToUint64());
    }
    return result;
}

bool LobbyManager::is_member(const std::uint64_t steam_id) const {
    const std::vector<std::uint64_t> current_members = members();
    return std::ranges::find(current_members, steam_id) != current_members.end();
}

std::uint64_t LobbyManager::owner_id() const {
    if (lobby_id_ == 0U) {
        return 0U;
    }
    return SteamMatchmaking()->GetLobbyOwner(CSteamID{lobby_id_}).ConvertToUint64();
}

std::uint64_t LobbyManager::lobby_id() const noexcept { return lobby_id_; }

LobbyMetadata LobbyManager::metadata() const {
    if (lobby_id_ == 0U) {
        throw LobbyError("No active Lobby");
    }
    const CSteamID lobby{lobby_id_};
    LobbyMetadata result;
    result.project_id = get_lobby_data(lobby, project_id_key);
    result.protocol_version = get_lobby_data(lobby, protocol_version_key);
    result.application_version = get_lobby_data(lobby, application_version_key);
    result.tunnel_type = get_lobby_data(lobby, tunnel_type_key);
    result.host_steam_id = parse_integer<std::uint64_t>(get_lobby_data(lobby, host_steam_id_key),
                                                        host_steam_id_key.data());
    result.session_status = get_lobby_data(lobby, session_status_key);
    result.session_nonce = get_lobby_data(lobby, session_nonce_key);
    result.max_clients =
        parse_integer<std::uint8_t>(get_lobby_data(lobby, max_clients_key), max_clients_key.data());
    const auto virtual_port = get_lobby_data(lobby, "steam_virtual_port");
    result.steam_virtual_port =
        virtual_port.empty() ? 0U
                             : parse_integer<std::uint16_t>(virtual_port, "steam_virtual_port");
    return result;
}

bool LobbyManager::set_session_status(const std::string& status) const {
    return lobby_id_ != 0U && !status.empty() &&
           SteamMatchmaking()->SetLobbyData(CSteamID{lobby_id_}, session_status_key.data(),
                                            status.c_str());
}

void LobbyManager::set_membership_handler(MembershipHandler handler) {
    membership_handler_ = std::move(handler);
}

bool LobbyManager::request_member_leave(const std::uint64_t steam_id) const {
    if (lobby_id_ == 0U || steam_id == 0U || steam_id == owner_id() || !is_member(steam_id) ||
        SteamUser()->GetSteamID().ConvertToUint64() != owner_id()) {
        return false;
    }
    const std::string message = make_lobby_kick_message(steam_id);
    return SteamMatchmaking()->SendLobbyChatMsg(CSteamID{lobby_id_}, message.data(),
                                                static_cast<int>(message.size()));
}

void LobbyManager::set_kick_handler(KickHandler handler) { kick_handler_ = std::move(handler); }

void LobbyManager::on_lobby_created(LobbyCreated_t* event, const bool io_failure) {
    if (pending_cancelled_) {
        if (event && !io_failure && event->m_eResult == k_EResultOK) {
            SteamMatchmaking()->LeaveLobby(CSteamID{event->m_ulSteamIDLobby});
        }
        pending_metadata_.reset();
        completion_handler_ = {};
        return;
    }
    if (event == nullptr || io_failure || event->m_eResult != k_EResultOK ||
        event->m_ulSteamIDLobby == 0U) {
        const std::string error =
            io_failure ? "Steam I/O failure while creating Lobby" : "Steam failed to create Lobby";
        pending_metadata_.reset();
        if (completion_handler_) {
            completion_handler_(0U, error);
        }
        return;
    }

    lobby_id_ = event->m_ulSteamIDLobby;
    if (!pending_metadata_ || !write_metadata(*pending_metadata_)) {
        leave_lobby();
        pending_metadata_.reset();
        if (completion_handler_) {
            completion_handler_(0U, "Failed to write required Lobby metadata");
        }
        return;
    }

    pending_metadata_.reset();
    if (completion_handler_) {
        completion_handler_(lobby_id_, {});
    }
}

void LobbyManager::on_lobby_entered(LobbyEnter_t* event, const bool io_failure) {
    if (pending_cancelled_) {
        if (event && !io_failure &&
            event->m_EChatRoomEnterResponse == k_EChatRoomEnterResponseSuccess) {
            SteamMatchmaking()->LeaveLobby(CSteamID{event->m_ulSteamIDLobby});
        }
        completion_handler_ = {};
        return;
    }
    if (event == nullptr || io_failure ||
        event->m_EChatRoomEnterResponse != k_EChatRoomEnterResponseSuccess ||
        event->m_ulSteamIDLobby == 0U) {
        const std::string error = io_failure ? "Steam I/O failure while joining Lobby"
                                             : "Steam refused the Lobby join request";
        if (completion_handler_) {
            completion_handler_(0U, error);
        }
        return;
    }

    lobby_id_ = event->m_ulSteamIDLobby;
    if (completion_handler_) {
        completion_handler_(lobby_id_, {});
    }
}

void LobbyManager::on_lobby_chat_updated(LobbyChatUpdate_t* event) {
    if (event == nullptr || event->m_ulSteamIDLobby != lobby_id_) {
        return;
    }
    const std::optional<LobbyMembershipChange> change =
        classify_lobby_membership_change(event->m_rgfChatMemberStateChange);
    if (!change) {
        return;
    }

    const LobbyMembershipEvent membership_event{
        .lobby_id = event->m_ulSteamIDLobby,
        .steam_id = event->m_ulSteamIDUserChanged,
        .change = *change,
    };
    const std::uint64_t local_steam_id = SteamUser()->GetSteamID().ConvertToUint64();
    if (invalidates_local_lobby(membership_event, local_steam_id)) {
        lobby_id_ = 0U;
    }
    if (membership_handler_) {
        membership_handler_(membership_event);
    }
}

void LobbyManager::on_lobby_chat_message(LobbyChatMsg_t* event) {
    if (event == nullptr || event->m_ulSteamIDLobby != lobby_id_ || !kick_handler_ ||
        event->m_eChatEntryType != k_EChatEntryTypeChatMsg ||
        event->m_ulSteamIDUser != owner_id()) {
        return;
    }

    std::array<char, maximum_control_message_size> buffer{};
    CSteamID sender;
    EChatEntryType entry_type = k_EChatEntryTypeInvalid;
    const int bytes_read = SteamMatchmaking()->GetLobbyChatEntry(
        CSteamID{lobby_id_}, static_cast<int>(event->m_iChatID), &sender, buffer.data(),
        static_cast<int>(buffer.size()), &entry_type);
    if (bytes_read <= 0 || bytes_read > static_cast<int>(buffer.size()) ||
        entry_type != k_EChatEntryTypeChatMsg || sender.ConvertToUint64() != owner_id()) {
        return;
    }

    const std::optional<std::uint64_t> target = parse_lobby_kick_message(
        std::string_view{buffer.data(), static_cast<std::size_t>(bytes_read)});
    const std::uint64_t local_id = SteamUser()->GetSteamID().ConvertToUint64();
    if (target && *target == local_id && local_id != owner_id()) {
        kick_handler_(*target);
    }
}

bool LobbyManager::write_metadata(const LobbyMetadata& metadata) const {
    if (lobby_id_ == 0U) {
        return false;
    }
    const CSteamID lobby{lobby_id_};
    const std::array<std::pair<std::string_view, std::string>, 9> values{{
        {project_id_key, metadata.project_id},
        {protocol_version_key, metadata.protocol_version},
        {application_version_key, metadata.application_version},
        {tunnel_type_key, metadata.tunnel_type},
        {host_steam_id_key, std::to_string(metadata.host_steam_id)},
        {session_status_key, metadata.session_status},
        {session_nonce_key, metadata.session_nonce},
        {max_clients_key, std::to_string(metadata.max_clients)},
        {"steam_virtual_port", std::to_string(metadata.steam_virtual_port)},
    }};
    for (const auto& [key, value] : values) {
        if (!SteamMatchmaking()->SetLobbyData(lobby, key.data(), value.c_str())) {
            return false;
        }
    }
    return true;
}

} // namespace steam_tunnel
