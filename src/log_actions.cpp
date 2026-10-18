#include "steam_tunnel/log_actions.hpp"
#include "steam_tunnel/resource_ids.h"

#include <Windows.h>
#include <shobjidl.h>
#include <spdlog/spdlog.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <future>
#include <limits>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>

namespace steam_tunnel {
namespace {
constexpr UINT execute_message = WM_APP + 20;
constexpr UINT stop_message = WM_APP + 21;

void check(HRESULT result) {
    if (FAILED(result))
        throw LogError("log_dialog_failed");
}
std::wstring export_name() {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
    if (localtime_s(&local, &now) != 0)
        throw LogError("log_dialog_failed");
    std::array<wchar_t, 80> name{};
    if (!std::wcsftime(name.data(), name.size(), L"steam-tunnel-%Y-%m-%d_%H-%M-%S.log", &local))
        throw LogError("log_dialog_failed");
    return name.data();
}
void copy_text(const LogSnapshot& snapshot, HWND owner, std::stop_token stop) {
    const auto text = snapshot.read_all();
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw LogError("log_copy_failed");
    const auto length = static_cast<int>(text.size());
    const int characters =
        length ? MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0) : 0;
    if (length && !characters)
        throw LogError("log_copy_failed");
    const auto memory =
        GlobalAlloc(GMEM_MOVEABLE, (static_cast<std::size_t>(characters) + 1) * sizeof(wchar_t));
    if (!memory)
        throw LogError("log_copy_failed");
    bool clipboard_open{};
    try {
        auto* data = static_cast<wchar_t*>(GlobalLock(memory));
        if (!data)
            throw LogError("log_copy_failed");
        const bool converted =
            !length || MultiByteToWideChar(CP_UTF8, 0, text.data(), length, data, characters) != 0;
        data[characters] = L'\0';
        GlobalUnlock(memory);
        if (!converted)
            throw LogError("log_copy_failed");
        for (int attempt = 0; attempt < 10 && !stop.stop_requested(); ++attempt) {
            clipboard_open = OpenClipboard(owner) != FALSE;
            if (clipboard_open)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds{20});
        }
        if (stop.stop_requested())
            throw LogError("log_cancelled");
        if (!clipboard_open || !EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory))
            throw LogError("log_copy_failed");
    } catch (...) {
        if (clipboard_open)
            CloseClipboard();
        GlobalFree(memory);
        throw;
    }
    // SetClipboardData transferred ownership of the unlocked movable allocation to Windows.
    CloseClipboard();
}
} // namespace

class LogActions::Impl final {
  public:
    Impl(std::shared_ptr<LogFile> file, SavePicker picker)
        : file_{std::move(file)}, picker_{std::move(picker)} {
        if (!file_)
            throw std::invalid_argument("Log actions require an active log source");
        std::promise<HWND> ready;
        auto result = ready.get_future();
        worker_ = std::jthread([this, ready = std::move(ready)](std::stop_token stop) mutable {
            run(std::move(ready), stop);
        });
        window_ = result.get();
    }
    ~Impl() { shutdown(); }
    bool submit(ControlAction action, std::string id, std::string language) {
        if (action != ControlAction::copy_logs && action != ControlAction::save_logs)
            throw std::invalid_argument("Unsupported log action");
        if (!worker_.joinable() || busy_.exchange(true))
            return false;
        {
            std::scoped_lock lock{mutex_};
            task_ = Task{action, std::move(id), std::move(language)};
        }
        if (!PostMessageW(window_, execute_message, 0, 0)) {
            busy_ = false;
            throw LogError("log_dialog_failed");
        }
        return true;
    }
    bool busy() const noexcept { return busy_; }
    std::vector<ControlResult> take_results() {
        std::scoped_lock lock{mutex_};
        std::vector<ControlResult> result;
        result.swap(results_);
        return result;
    }
    void shutdown() noexcept {
        if (!worker_.joinable())
            return;
        worker_.request_stop();
        PostMessageW(window_, stop_message, 0, 0);
        worker_.join();
    }

  private:
    struct Task {
        ControlAction action;
        std::string id;
        std::string language;
    };
    std::optional<std::filesystem::path> pick(const LogSnapshot& snapshot,
                                              const std::string& language) {
        if (picker_)
            return picker_(snapshot, stop_);
        spdlog::debug("Creating Windows log save dialog on its STA worker");
        check(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&dialog_)));
        spdlog::debug("Windows log save dialog created");
        DWORD options{};
        check(dialog_->GetOptions(&options));
        check(dialog_->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT));
        const COMDLG_FILTERSPEC types[] = {{L"Log files (*.log)", L"*.log"}};
        check(dialog_->SetFileTypes(1, types));
        check(dialog_->SetDefaultExtension(L"log"));
        check(dialog_->SetFileName(export_name().c_str()));
        auto resolved = language;
        if (resolved == "auto") {
            const auto id = PRIMARYLANGID(GetUserDefaultUILanguage());
            resolved = id == LANG_RUSSIAN ? "ru" : id == LANG_UKRAINIAN ? "uk" : "en";
        }
        check(dialog_->SetTitle(resolved == "ru"   ? L"Сохранить журнал"
                                : resolved == "uk" ? L"Зберегти журнал"
                                                   : L"Save logs"));
        spdlog::debug("Showing Windows log save dialog");
        show_attempts_ = 0;
        SetTimer(window_, 1, 250, nullptr);
        // The browser is a separate process; a hidden tool-window parent can hide the dialog
        // from Windows task switching. Let the dialog own its visible top-level window.
        const HRESULT shown = dialog_->Show(nullptr);
        KillTimer(window_, 1);
        spdlog::debug("Windows log save dialog completed with HRESULT {}",
                      static_cast<unsigned long>(shown));
        SetWindowPos(window_, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW | SWP_NOACTIVATE);
        if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            dialog_.Reset();
            return {};
        }
        check(shown);
        Microsoft::WRL::ComPtr<IShellItem> item;
        check(dialog_->GetResult(&item));
        PWSTR path{};
        check(item->GetDisplayName(SIGDN_FILESYSPATH, &path));
        struct FreePath {
            void operator()(wchar_t* value) const { CoTaskMemFree(value); }
        };
        const std::unique_ptr<wchar_t, FreePath> owned{path};
        const std::filesystem::path result{owned.get()};
        dialog_.Reset();
        return result;
    }
    void execute() noexcept {
        std::optional<Task> task;
        {
            std::scoped_lock lock{mutex_};
            task.swap(task_);
        }
        if (!task)
            return;
        ControlResult result{std::move(task->id), "succeeded"};
        try {
            if (stop_.stop_requested())
                throw LogError("log_cancelled");
            const auto snapshot = file_->snapshot();
            if (task->action == ControlAction::copy_logs)
                copy_text(snapshot, window_, stop_);
            else {
                const auto destination = pick(snapshot, task->language);
                if (!destination || stop_.stop_requested())
                    result.state = "cancelled";
                else
                    snapshot.save(*destination, stop_);
            }
        } catch (const LogError& error) {
            result.state =
                stop_.stop_requested() || std::string_view{error.what()} == "log_cancelled"
                    ? "cancelled"
                    : "failed";
            result.error_code = result.state == "failed" ? error.what() : "";
        } catch (const std::bad_alloc&) {
            result.state = "failed";
            result.error_code =
                task->action == ControlAction::copy_logs ? "log_copy_failed" : "log_write_failed";
        } catch (const std::exception& error) {
            result.state = "failed";
            result.error_code = "log_operation_failed";
            result.detail = error.what();
        }
        dialog_.Reset();
        SetWindowPos(window_, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_HIDEWINDOW | SWP_NOACTIVATE);
        std::scoped_lock lock{mutex_};
        results_.push_back(std::move(result));
        busy_ = false;
    }
    static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        // Window userdata is the non-owning worker context required by the Win32 callback ABI.
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self =
                static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lparam)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            self->window_ = window;
        }
        if (self && message == execute_message) {
            self->execute();
            return 0;
        }
        if (self && message == WM_TIMER && wparam == 1) {
            // Shell dialogs may inherit a hidden startup state. Reveal the actual dialog once
            // its HWND exists, rather than stealing focus from a temporary zero-size owner.
            Microsoft::WRL::ComPtr<IOleWindow> native;
            HWND dialog{};
            if (self->dialog_ && SUCCEEDED(self->dialog_.As(&native)) &&
                SUCCEEDED(native->GetWindow(&dialog)) && dialog) {
                KillTimer(window, 1);
                if (!IsWindowVisible(dialog))
                    ShowWindow(dialog, SW_SHOWNORMAL);
                SetForegroundWindow(dialog);
            } else if (++self->show_attempts_ >= 20)
                KillTimer(window, 1);
            return 0;
        }
        if (self && message == stop_message) {
            if (self->dialog_)
                self->dialog_->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
    void run(std::promise<HWND> ready, std::stop_token stop) noexcept {
        bool initialized{}, registered{}, delivered{};
        const auto instance = GetModuleHandleW(nullptr);
        const auto name = L"SteamNetworkLobby.LogActions." + std::to_wstring(GetCurrentThreadId());
        try {
            stop_ = stop;
            check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
            initialized = true;
            WNDCLASSEXW type{};
            type.cbSize = sizeof(type);
            type.hInstance = instance;
            type.lpfnWndProc = window_proc;
            type.lpszClassName = name.c_str();
            type.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                       IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                                       GetSystemMetrics(SM_CYICON), LR_SHARED));
            type.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON),
                                                         IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                                         GetSystemMetrics(SM_CYSMICON), LR_SHARED));
            if (!RegisterClassExW(&type))
                throw LogError("log_dialog_failed");
            registered = true;
            window_ = CreateWindowExW(WS_EX_TOOLWINDOW, name.c_str(), L"Steam P2P Tunnel", WS_POPUP,
                                      0, 0, 0, 0, nullptr, nullptr, instance, this);
            if (!window_)
                throw LogError("log_dialog_failed");
            // Consume STARTUPINFO's initial show command on the zero-size owner. Otherwise a
            // hidden launch can hide the first file dialog while Show() keeps waiting for it.
            ShowWindow(window_, SW_HIDE);
            SetWindowPos(window_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_HIDEWINDOW | SWP_NOACTIVATE);
            ready.set_value(window_);
            delivered = true;
            MSG message{};
            while (!stop.stop_requested()) {
                const auto received = GetMessageW(&message, nullptr, 0, 0);
                if (received == -1)
                    throw LogError("log_dialog_failed");
                if (!received)
                    break;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        } catch (...) {
            if (!delivered)
                ready.set_exception(std::current_exception());
            else {
                std::scoped_lock lock{mutex_};
                if (task_)
                    results_.push_back({task_->id, "failed", "log_dialog_failed", {}});
                busy_ = false;
            }
        }
        dialog_.Reset();
        if (window_)
            DestroyWindow(window_);
        if (registered)
            UnregisterClassW(name.c_str(), instance);
        if (initialized)
            CoUninitialize();
    }
    std::shared_ptr<LogFile> file_;
    SavePicker picker_;
    std::jthread worker_;
    std::stop_token stop_;
    HWND window_{};
    std::atomic_bool busy_{};
    std::mutex mutex_;
    std::optional<Task> task_;
    std::vector<ControlResult> results_;
    Microsoft::WRL::ComPtr<IFileSaveDialog> dialog_;
    unsigned show_attempts_{};
};

LogActions::LogActions(std::shared_ptr<LogFile> file, SavePicker picker)
    : impl_{std::make_unique<Impl>(std::move(file), std::move(picker))} {}
LogActions::~LogActions() = default;
bool LogActions::submit(ControlAction action, std::string id, std::string language) {
    return impl_->submit(action, std::move(id), std::move(language));
}
bool LogActions::busy() const noexcept { return impl_->busy(); }
std::vector<ControlResult> LogActions::take_results() { return impl_->take_results(); }
void LogActions::shutdown() noexcept { impl_->shutdown(); }
} // namespace steam_tunnel
