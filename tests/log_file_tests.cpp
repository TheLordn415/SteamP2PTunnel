#include "steam_tunnel/log_actions.hpp"
#include "steam_tunnel/log_file.hpp"

#include <Windows.h>
#include <catch2/catch_test_macros.hpp>
#include <spdlog/logger.h>
#include <spdlog/pattern_formatter.h>

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>

namespace {
class LogDirectory final {
  public:
    LogDirectory() {
        path = std::filesystem::temp_directory_path() /
               ("steam-tunnel-log-test-" + std::to_string(GetCurrentProcessId()) + "-" +
                std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directory(path);
    }
    ~LogDirectory() {
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(path))
            std::filesystem::remove(entry.path(), ignored);
        std::filesystem::remove(path, ignored);
    }
    std::filesystem::path path;
    std::filesystem::path source() const { return path / L"журнал.log"; }
};
void write(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream{path, std::ios::binary};
    stream << text;
}
std::string read(const std::filesystem::path& path) {
    std::ifstream stream{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{stream}, {}};
}
std::vector<steam_tunnel::ControlResult> wait_results(steam_tunnel::LogActions& actions) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (actions.busy() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    REQUIRE_FALSE(actions.busy());
    return actions.take_results();
}
} // namespace

TEST_CASE("Log readers include existing history and flush new info records") {
    LogDirectory directory;
    write(directory.source(), "previous session\n");
    steam_tunnel::LogFile file{directory.source()};
    spdlog::logger logger{"reader", file.sink()};
    logger.set_formatter(
        std::make_unique<spdlog::pattern_formatter>("%v", spdlog::pattern_time_type::local, "\n"));
    const auto initial = file.read();
    REQUIRE(initial.text == "previous session\n");
    logger.info("Новий запис <script>alert('text')</script> 😀");
    const auto next = file.read(initial.next_cursor);
    REQUIRE_FALSE(next.reset);
    REQUIRE(next.text == "Новий запис <script>alert('text')</script> 😀\n");
    REQUIRE(file.read(next.next_cursor).text.empty());
    const auto captured = file.snapshot();
    logger.info("later");
    REQUIRE(captured.read_all().find("later") == std::string::npos);
    REQUIRE(file.snapshot().read_all().find("later") != std::string::npos);
}

TEST_CASE("Log pages bound large files and never split a valid UTF8 sequence") {
    LogDirectory directory;
    write(directory.source(), "first\n");
    steam_tunnel::LogFile file{directory.source()};
    const auto first = file.read();
    {
        std::ofstream stream{directory.source(), std::ios::binary | std::ios::app};
        stream << std::string(256U * 1024U - 1U, 'a') << "😀tail\n";
    }
    const auto part = file.read(first.next_cursor);
    REQUIRE(part.text.size() == 256U * 1024U - 1U);
    REQUIRE(file.read(part.next_cursor).text == "😀tail\n");
    {
        std::ofstream stream{directory.source(), std::ios::binary | std::ios::app};
        stream << std::string(2U * 1024U * 1024U, 'x');
    }
    const auto tail = file.read(first.next_cursor);
    REQUIRE(tail.reset);
    REQUIRE(tail.truncated);
    REQUIRE(tail.text.size() <= 256U * 1024U);
    REQUIRE(file.snapshot().read_all().size() > 2U * 1024U * 1024U);
}

TEST_CASE("Log cursors recover from truncation and reject malformed offsets") {
    LogDirectory directory;
    write(directory.source(), "old content\n");
    steam_tunnel::LogFile file{directory.source()};
    const auto first = file.read();
    write(directory.source(), "new\n");
    const auto reset = file.read(first.next_cursor);
    REQUIRE(reset.reset);
    REQUIRE(reset.text == "new\n");
    for (const auto cursor :
         {"../../config.json", "1:18446744073709551616", "1:", "1:3&path=x", "1"})
        REQUIRE_THROWS_AS(file.read(cursor), steam_tunnel::LogError);
    REQUIRE_THROWS_AS(steam_tunnel::LogSnapshot{directory.path / "missing.log"},
                      steam_tunnel::LogError);
}

TEST_CASE("Log exports save a complete fixed snapshot and protect the source and hard links") {
    LogDirectory directory;
    const std::string text = "Початок\n" + std::string(2U * 1024U * 1024U, 'x') + "\nКінець\n";
    write(directory.source(), text);
    steam_tunnel::LogFile file{directory.source()};
    const auto snapshot = file.snapshot();
    spdlog::logger logger{"export", file.sink()};
    logger.info("excluded from snapshot");
    const auto destination = directory.path / L"копія.log";
    write(destination, "previous export");
    snapshot.save(destination);
    REQUIRE(read(destination) == text);
    REQUIRE_THROWS_AS(snapshot.save(directory.source()), steam_tunnel::LogError);
    const auto alias = directory.path / "hardlink.log";
    std::filesystem::create_hard_link(directory.source(), alias);
    REQUIRE_THROWS_AS(snapshot.save(alias), steam_tunnel::LogError);
    REQUIRE_THROWS_AS(snapshot.save(directory.path / "absent" / "output.log"),
                      steam_tunnel::LogError);
    std::stop_source stop;
    stop.request_stop();
    REQUIRE_THROWS_AS(snapshot.save(destination, stop.get_token()), steam_tunnel::LogError);
    REQUIRE(read(destination) == text);
    const HANDLE locked = CreateFileW(destination.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    REQUIRE(locked != INVALID_HANDLE_VALUE);
    bool failed{};
    try {
        snapshot.save(destination);
    } catch (const steam_tunnel::LogError&) {
        failed = true;
    }
    CloseHandle(locked);
    REQUIRE(failed);
    REQUIRE(read(destination) == text);
    for (const auto& entry : std::filesystem::directory_iterator(directory.path))
        REQUIRE(entry.path().filename().wstring().find(L".tmp.") == std::wstring::npos);
}

TEST_CASE("Native log operations run independently and serialize requests") {
    LogDirectory directory;
    write(directory.source(), "history\n");
    auto file = std::make_shared<steam_tunnel::LogFile>(directory.source());
    std::atomic_bool entered{}, release{};
    steam_tunnel::LogActions actions{
        file, [&](const auto&, std::stop_token stop) -> std::optional<std::filesystem::path> {
            entered = true;
            while (!release && !stop.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds{2});
            return stop.stop_requested() ? std::nullopt
                                         : std::optional{directory.path / "export.log"};
        }};
    REQUIRE(actions.submit(steam_tunnel::ControlAction::save_logs, "one"));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (!entered && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    REQUIRE(entered);
    REQUIRE_FALSE(actions.submit(steam_tunnel::ControlAction::copy_logs, "two"));
    spdlog::logger logger{"parallel", file->sink()};
    logger.info("written while the picker is open");
    REQUIRE(file->read().text.find("written while the picker is open") != std::string::npos);
    release = true;
    const auto results = wait_results(actions);
    REQUIRE(results.size() == 1);
    REQUIRE(results.front().state == "succeeded");
    REQUIRE(read(directory.path / "export.log") == "history\n");
    entered = release = false;
    REQUIRE(actions.submit(steam_tunnel::ControlAction::save_logs, "cancel"));
    actions.shutdown();
}

TEST_CASE("Cancelling a log picker is a successful cancellation without an output file") {
    LogDirectory directory;
    auto file = std::make_shared<steam_tunnel::LogFile>(directory.source());
    steam_tunnel::LogActions actions{file,
                                     [](const auto&, std::stop_token) { return std::nullopt; }};
    REQUIRE(actions.submit(steam_tunnel::ControlAction::save_logs, "cancel"));
    const auto results = wait_results(actions);
    REQUIRE(results.size() == 1);
    REQUIRE(results.front().state == "cancelled");
    REQUIRE(results.front().error_code.empty());
}

TEST_CASE("Native log copying uses an isolated Unicode clipboard") {
    std::array<wchar_t, 256> station_name{};
    DWORD needed{};
    REQUIRE(GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, station_name.data(),
                                      static_cast<DWORD>(station_name.size() * sizeof(wchar_t)),
                                      &needed));
    if (!std::wstring_view{station_name.data()}.starts_with(L"SteamTunnelClipboardTest")) {
        // Clipboard contents belong to a window station. Run the probe in a disposable station
        // instead of reading, replacing, or trying to reconstruct the user's clipboard formats.
        struct Station {
            HWINSTA station{};
            HDESK desktop{};
            ~Station() {
                if (desktop)
                    CloseDesktop(desktop);
                if (station)
                    CloseWindowStation(station);
            }
        } isolated;
        const auto name = L"SteamTunnelClipboardTest" + std::to_wstring(GetCurrentProcessId());
        isolated.station = CreateWindowStationW(name.c_str(), 0, WINSTA_ALL_ACCESS, nullptr);
        if (!isolated.station)
            SKIP("Private window stations unavailable (Windows error "
                 << GetLastError() << "); the user clipboard is left untouched");
        const auto original = GetProcessWindowStation();
        REQUIRE(SetProcessWindowStation(isolated.station));
        isolated.desktop = CreateDesktopW(L"Probe", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        const bool restored = SetProcessWindowStation(original) != FALSE;
        REQUIRE(restored);
        if (!isolated.desktop)
            SKIP("Private clipboard desktop unavailable; the user clipboard is left untouched");
        std::array<wchar_t, 32768> executable{};
        REQUIRE(
            GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size())));
        std::wstring command = L"\"" + std::wstring{executable.data()} +
                               L"\" \"Native log copying uses an isolated Unicode clipboard\"";
        std::wstring desktop = name + L"\\Probe";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.lpDesktop = desktop.data();
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION child{};
        REQUIRE(CreateProcessW(executable.data(), command.data(), nullptr, nullptr, FALSE, 0,
                               nullptr, nullptr, &startup, &child));
        const auto waited = WaitForSingleObject(child.hProcess, 10000);
        if (waited != WAIT_OBJECT_0) {
            TerminateProcess(child.hProcess, 1);
            WaitForSingleObject(child.hProcess, 2000);
        }
        DWORD exit_code{};
        const bool received = GetExitCodeProcess(child.hProcess, &exit_code) != FALSE;
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        REQUIRE(waited == WAIT_OBJECT_0);
        REQUIRE(received);
        REQUIRE(exit_code == 0);
        return;
    }
    LogDirectory directory;
    const std::string text =
        "Україна / Русский / English 😀\n" + std::string(1100000, 'x') + "\nend";
    write(directory.source(), text);
    auto file = std::make_shared<steam_tunnel::LogFile>(directory.source());
    steam_tunnel::LogActions actions{file};
    REQUIRE(actions.submit(steam_tunnel::ControlAction::copy_logs, "copy-full"));
    const auto results = wait_results(actions);
    REQUIRE(results.size() == 1);
    REQUIRE(results.front().state == "succeeded");
    REQUIRE(OpenClipboard(nullptr));
    const auto memory = GetClipboardData(CF_UNICODETEXT);
    const auto* data = memory ? static_cast<const wchar_t*>(GlobalLock(memory)) : nullptr;
    const std::wstring copied = data ? data : L"";
    if (data)
        GlobalUnlock(memory);
    CloseClipboard();
    const std::wstring expected =
        L"Україна / Русский / English 😀\n" + std::wstring(1100000, L'x') + L"\nend";
    REQUIRE(copied.compare(expected) == 0);
}
