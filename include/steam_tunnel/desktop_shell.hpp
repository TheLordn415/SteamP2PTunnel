#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace steam_tunnel {

/** @brief Owns a zero-area Windows window, tray icon, and single-instance activation endpoint.
 * The tool window is activated only while its menu is displayed and stays out of the taskbar.
 * All methods and callbacks run on the constructing thread, which must regularly call pump().
 */
class DesktopShell final {
  public:
    /** @brief Activation receives zero to reopen the UI or a Steam Lobby ID to join. */
    using ActivateHandler = std::function<void(std::uint64_t)>;

    /** @brief Creates an inert shell; the instance key also identifies its Windows message class.
     * @param show_tray False only for isolated native-message tests without notification UI.
     */
    DesktopShell(ActivateHandler activate, std::function<void()> quit,
                 std::wstring instance_key = L"SteamNetworkLobby.Browser.480",
                 bool show_tray = true);
    ~DesktopShell();
    DesktopShell(const DesktopShell&) = delete;
    DesktopShell& operator=(const DesktopShell&) = delete;

    /** @brief Starts the primary shell or forwards activation to the existing instance.
     * @return True for the primary instance; false after successfully notifying another process.
     * @throws std::runtime_error if the window or activation endpoint cannot be created/reached.
     */
    [[nodiscard]] bool start(std::uint64_t lobby_id = 0);

    /** @brief Dispatches pending native messages without blocking the Steam callback thread. */
    void pump();
    /** @brief Selects en/ru/uk tray menu labels; auto follows the Windows UI language. */
    void set_language(std::string_view language);
    /** @brief Reports whether Explorer accepted the notification icon. */
    [[nodiscard]] bool tray_available() const noexcept;

  private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace steam_tunnel
