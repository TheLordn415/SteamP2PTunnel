#include "steam_tunnel/application.hpp"
#include "steam_tunnel/cli.hpp"

#include <Windows.h>
#include <shellapi.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <fcntl.h>
#include <io.h>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::string utf8(const std::wstring_view value) {
    if (value.empty())
        return {};
    const int size =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                            static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        throw std::runtime_error("Cannot decode the Windows command line");
    std::string result(static_cast<std::size_t>(size), '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                             static_cast<int>(value.size()), result.data(), size, nullptr, nullptr))
        throw std::runtime_error("Cannot decode the Windows command line");
    return result;
}

HANDLE duplicate_standard_handle(const DWORD kind) {
    const HANDLE original = GetStdHandle(kind);
    HANDLE duplicate{};
    if (original && original != INVALID_HANDLE_VALUE &&
        DuplicateHandle(GetCurrentProcess(), original, GetCurrentProcess(), &duplicate, 0, FALSE,
                        DUPLICATE_SAME_ACCESS))
        return duplicate;
    return nullptr;
}

void bind_stream(FILE* stream, HANDLE handle, const DWORD kind, const bool input) {
    if (!handle)
        handle = duplicate_standard_handle(kind);
    if (!handle)
        return;
    FILE* reopened{};
    if (freopen_s(&reopened, "NUL", input ? "r" : "w", stream) != 0) {
        CloseHandle(handle);
        return;
    }
    // The CRT takes ownership of the duplicated Win32 handle via its pointer-sized descriptor.
    const int descriptor = _open_osfhandle(reinterpret_cast<std::intptr_t>(handle),
                                           _O_TEXT | (input ? _O_RDONLY : _O_WRONLY));
    if (descriptor < 0) {
        CloseHandle(handle);
        return;
    }
    const bool bound = _dup2(descriptor, _fileno(stream)) == 0;
    _close(descriptor);
    if (bound)
        SetStdHandle(kind, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stream))));
}

void attach_cli_streams() {
    // Preserve redirected pipes before AttachConsole can replace the standard handle table.
    const std::array handles{duplicate_standard_handle(STD_INPUT_HANDLE),
                             duplicate_standard_handle(STD_OUTPUT_HANDLE),
                             duplicate_standard_handle(STD_ERROR_HANDLE)};
    if (!AttachConsole(ATTACH_PARENT_PROCESS) && GetLastError() != ERROR_ACCESS_DENIED &&
        !handles[1] && !handles[2])
        AllocConsole();
    bind_stream(stdin, handles[0], STD_INPUT_HANDLE, true);
    bind_stream(stdout, handles[1], STD_OUTPUT_HANDLE, false);
    bind_stream(stderr, handles[2], STD_ERROR_HANDLE, false);
    std::cin.clear();
    std::cout.clear();
    std::cerr.clear();
}

struct ArgumentListDeleter {
    void operator()(wchar_t** arguments) const noexcept { LocalFree(arguments); }
};

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    bool gui = true;
    try {
        int argc{};
        const std::unique_ptr<wchar_t*, ArgumentListDeleter> argv{
            CommandLineToArgvW(GetCommandLineW(), &argc)};
        if (!argv)
            throw std::runtime_error("Cannot read the Windows command line");
        std::vector<std::string> arguments;
        arguments.reserve(static_cast<std::size_t>(argc));
        for (int index = 0; index < argc; ++index) {
            arguments.push_back(utf8(argv.get()[index]));
        }
        const bool steam_launch = arguments.size() > 1U && arguments[1] == "+connect_lobby";
        // --config alone keeps GUI mode; explicit commands/help/errors retain CLI diagnostics.
        gui = argc == 1 || (arguments.size() == 3U && arguments[1] == "--config") || steam_launch;
        auto options = steam_tunnel::parse_cli(std::move(arguments));
        if (steam_launch)
            options.command = steam_tunnel::Command::gui;
        gui = options.command == steam_tunnel::Command::gui;
        if (!gui)
            attach_cli_streams();
        if (gui) {
            // GUI launches have no console; keep legacy diagnostic writes on valid CRT streams.
            FILE* ignored{};
            freopen_s(&ignored, "NUL", "w", stdout);
            freopen_s(&ignored, "NUL", "w", stderr);
        }
        steam_tunnel::Application application;
        return application.run(options);
    } catch (const steam_tunnel::CliHelp& help) {
        attach_cli_streams();
        std::cout << help.what();
        return 0;
    } catch (const steam_tunnel::CliError& error) {
        if (gui)
            MessageBoxA(nullptr, error.what(), "Steam P2P Tunnel", MB_OK | MB_ICONERROR);
        else {
            attach_cli_streams();
            std::cerr << "Command-line error: " << error.what() << '\n';
        }
        return 2;
    } catch (const std::exception& error) {
        if (gui)
            MessageBoxA(nullptr, error.what(), "Steam P2P Tunnel", MB_OK | MB_ICONERROR);
        else
            std::cerr << "Critical error: " << error.what() << '\n';
        return 1;
    }
}
