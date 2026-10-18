#include "steam_tunnel/desktop_shell.hpp"
#include "steam_tunnel/resource_ids.h"

#include <Windows.h>
#include <shellapi.h>

#include <chrono>
#include <cwchar>
#include <exception>
#include <stdexcept>
#include <thread>
#include <utility>

namespace steam_tunnel {
namespace {
constexpr UINT tray_message = WM_APP + 1;
constexpr UINT open_menu_id = 1;
constexpr UINT quit_menu_id = 2;
} // namespace

class DesktopShell::Impl final {
  public:
    Impl(ActivateHandler activate, std::function<void()> quit, std::wstring key, bool show_tray)
        : activate_{std::move(activate)}, quit_{std::move(quit)}, key_{std::move(key)},
          show_tray_{show_tray} {
        if (!activate_ || !quit_ || key_.empty())
            throw std::invalid_argument("Desktop shell requires callbacks and an instance key");
    }

    ~Impl() {
        release_menu_owner();
        if (tray_added_)
            Shell_NotifyIconW(NIM_DELETE, &icon_);
        if (menu_)
            DestroyMenu(menu_);
        if (window_)
            DestroyWindow(window_);
        if (registered_)
            UnregisterClassW(key_.c_str(), GetModuleHandleW(nullptr));
        if (mutex_)
            CloseHandle(mutex_);
    }

    bool start(const std::uint64_t lobby_id) {
        if (mutex_)
            throw std::logic_error("Desktop shell can only start once");
        activation_message_ = RegisterWindowMessageW((key_ + L".Activate").c_str());
        taskbar_created_ = RegisterWindowMessageW(L"TaskbarCreated");
        if (!activation_message_ || !taskbar_created_)
            throw std::runtime_error("Cannot register desktop messages");
        mutex_ = CreateMutexW(nullptr, FALSE, (L"Local\\" + key_).c_str());
        if (!mutex_)
            throw std::runtime_error("Cannot create the application instance mutex");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
            do {
                if (const HWND existing = FindWindowW(key_.c_str(), nullptr)) {
                    // Split the identifier into 32-bit words for Windows message marshalling.
                    if (PostMessageW(existing, activation_message_,
                                     static_cast<WPARAM>(lobby_id & 0xffffffffULL),
                                     static_cast<LPARAM>(lobby_id >> 32U)))
                        return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{25});
            } while (std::chrono::steady_clock::now() < deadline);
            throw std::runtime_error("The running application did not accept activation");
        }

        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = window_proc;
        window_class.hInstance = instance;
        window_class.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                           IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                                           GetSystemMetrics(SM_CYICON), LR_SHARED));
        window_class.hIconSm = static_cast<HICON>(
            LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        if (!window_class.hIcon || !window_class.hIconSm)
            throw std::runtime_error("Cannot load the embedded application icon");
        window_class.lpszClassName = key_.c_str();
        if (!RegisterClassExW(&window_class))
            throw std::runtime_error("Cannot register the tray window class");
        registered_ = true;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW, key_.c_str(), L"Steam P2P Tunnel", WS_POPUP, 0,
                                  0, 0, 0, nullptr, nullptr, instance, this);
        if (!window_)
            throw std::runtime_error("Cannot create the tray window");

        icon_.cbSize = sizeof(icon_);
        icon_.hWnd = window_;
        icon_.uID = 1;
        icon_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
        icon_.uCallbackMessage = tray_message;
        icon_.hIcon = window_class.hIconSm;
        wcscpy_s(icon_.szTip, L"Steam P2P Tunnel");
        add_tray();
        return true;
    }

    void pump() {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                quit_();
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        if (menu_owner_shown_) {
            GUITHREADINFO state{};
            state.cbSize = sizeof(state);
            if (GetGUIThreadInfo(GetCurrentThreadId(), &state) &&
                (state.hwndMenuOwner != window_ || (state.flags & GUI_POPUPMENUMODE) == 0))
                release_menu_owner();
        }
    }

    void set_language(const std::string_view language) {
        language_ = language;
        if (language_ == "auto") {
            switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
            case LANG_RUSSIAN:
                language_ = "ru";
                break;
            case LANG_UKRAINIAN:
                language_ = "uk";
                break;
            default:
                language_ = "en";
            }
        }
    }

    bool tray_available() const noexcept { return tray_added_; }

  private:
    void prepare_menu_owner() {
        // A hidden window cannot be activated reliably. This zero-area tool window gives its
        // owned menu foreground/topmost placement without creating a visible application window.
        if (!SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE))
            throw std::runtime_error("Cannot raise the tray menu owner");
        menu_owner_shown_ = true;
        if (!SetForegroundWindow(window_))
            OutputDebugStringW(L"Steam P2P Tunnel: foreground activation was declined\n");
    }

    void release_menu_owner() noexcept {
        if (!menu_owner_shown_)
            return;
        if (!SetWindowPos(window_, HWND_NOTOPMOST, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW | SWP_NOACTIVATE)) {
            OutputDebugStringW(L"Steam P2P Tunnel: could not hide the tray menu owner\n");
            return;
        }
        menu_owner_shown_ = false;
    }

    void add_tray() {
        if (!show_tray_)
            return;
        tray_added_ = Shell_NotifyIconW(NIM_ADD, &icon_) != FALSE;
        if (tray_added_) {
            icon_.uVersion = NOTIFYICON_VERSION_4;
            if (!Shell_NotifyIconW(NIM_SETVERSION, &icon_))
                OutputDebugStringW(L"Steam P2P Tunnel: tray version negotiation failed\n");
        }
    }

    void show_menu() {
        GUITHREADINFO state{};
        state.cbSize = sizeof(state);
        if (!GetGUIThreadInfo(GetCurrentThreadId(), &state))
            throw std::runtime_error("Cannot query the active tray menu");
        // Repeated tray notifications must not replace a menu that Windows is still tracking.
        if (state.hwndMenuOwner == window_ && (state.flags & GUI_POPUPMENUMODE) != 0)
            return;
        if (menu_) {
            DestroyMenu(menu_);
            menu_ = nullptr;
        }
        const HMENU menu = CreatePopupMenu();
        if (!menu)
            throw std::runtime_error("Cannot create the tray menu");
        const wchar_t* open_label = language_ == "ru"   ? L"Открыть интерфейс"
                                    : language_ == "uk" ? L"Відкрити інтерфейс"
                                                        : L"Open interface";
        const wchar_t* quit_label = language_ == "ru"   ? L"Завершить программу"
                                    : language_ == "uk" ? L"Завершити програму"
                                                        : L"Quit";
        const bool populated = AppendMenuW(menu, MF_STRING, open_menu_id, open_label) &&
                               AppendMenuW(menu, MF_SEPARATOR, 0, nullptr) &&
                               AppendMenuW(menu, MF_STRING, quit_menu_id, quit_label);
        if (!populated) {
            DestroyMenu(menu);
            throw std::runtime_error("Cannot populate the tray menu");
        }
        // A modal tray menu would pause Steam callbacks and command processing while open.
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_STYLE;
        info.dwStyle = MNS_MODELESS | MNS_AUTODISMISS;
        if (!SetMenuInfo(menu, &info)) {
            DestroyMenu(menu);
            throw std::runtime_error("Cannot configure the modeless tray menu");
        }
        menu_ = menu;
        POINT cursor{};
        GetCursorPos(&cursor);
        prepare_menu_owner();
        SetLastError(ERROR_SUCCESS);
        if (!TrackPopupMenuEx(menu, TPM_RIGHTBUTTON, cursor.x, cursor.y, window_, nullptr)) {
            const DWORD error = GetLastError();
            throw std::runtime_error("Cannot show the tray menu (Windows error " +
                                     std::to_string(error) + ')');
        }
        PostMessageW(window_, WM_NULL, 0, 0);
    }

    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam,
                                        LPARAM lparam) noexcept {
        // Win32 stores the non-owning C++ instance pointer in its pointer-sized window slot.
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            const auto* creation = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            self = static_cast<Impl*>(creation->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (self) {
            try {
                if (message == self->activation_message_) {
                    self->activate_(static_cast<std::uint64_t>(wparam & 0xffffffffULL) |
                                    (static_cast<std::uint64_t>(lparam) << 32U));
                    return 0;
                }
                if (message == self->taskbar_created_) {
                    self->tray_added_ = false;
                    self->add_tray();
                    return 0;
                }
                if (message == tray_message) {
                    const UINT event = LOWORD(lparam);
                    if (event == NIN_SELECT || event == NIN_KEYSELECT || event == WM_LBUTTONUP)
                        self->activate_(0);
                    else if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP)
                        self->show_menu();
                    return 0;
                }
                if (message == WM_COMMAND && lparam == 0 && HIWORD(wparam) == 0) {
                    if (LOWORD(wparam) == open_menu_id)
                        self->activate_(0);
                    else if (LOWORD(wparam) == quit_menu_id)
                        self->quit_();
                    return 0;
                }
                if (message == WM_CLOSE || (message == WM_ENDSESSION && wparam)) {
                    self->quit_();
                    return 0;
                }
            } catch (const std::exception& error) {
                self->release_menu_owner();
                // Exceptions must never unwind through the operating system's callback frame.
                MessageBoxA(window, error.what(), "Steam P2P Tunnel", MB_OK | MB_ICONERROR);
                return 0;
            }
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    ActivateHandler activate_;
    std::function<void()> quit_;
    std::wstring key_;
    std::string language_{"en"};
    bool show_tray_{};
    bool registered_{};
    bool tray_added_{};
    bool menu_owner_shown_{};
    HANDLE mutex_{};
    HWND window_{};
    HMENU menu_{};
    UINT activation_message_{};
    UINT taskbar_created_{};
    NOTIFYICONDATAW icon_{};
};

DesktopShell::DesktopShell(ActivateHandler activate, std::function<void()> quit,
                           std::wstring instance_key, bool show_tray)
    : impl_{std::make_unique<Impl>(std::move(activate), std::move(quit), std::move(instance_key),
                                   show_tray)} {}
DesktopShell::~DesktopShell() = default;
bool DesktopShell::start(const std::uint64_t lobby_id) { return impl_->start(lobby_id); }
void DesktopShell::pump() { impl_->pump(); }
void DesktopShell::set_language(std::string_view language) { impl_->set_language(language); }
bool DesktopShell::tray_available() const noexcept { return impl_->tray_available(); }

} // namespace steam_tunnel
