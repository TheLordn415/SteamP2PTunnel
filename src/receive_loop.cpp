#include "steam_tunnel/receive_loop.hpp"

#include <Windows.h>

#include <array>
#include <ratio>
#include <system_error>

namespace steam_tunnel {
namespace {

struct Handle {
    explicit Handle(HANDLE handle) noexcept : value{handle} {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { reset(); }

    void reset() noexcept {
        if (value)
            CloseHandle(value);
        value = nullptr;
    }

    HANDLE value;
};

} // namespace

void run_receive_loop(const std::stop_token stop,
                      const std::function<void(std::optional<ReceiveWaitSample>)>& poll) {
    const Handle stopped{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    if (!stopped.value)
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                "Cannot create Steam receive stop event");
    std::stop_callback wake_on_stop{stop, [&] { SetEvent(stopped.value); }};
    Handle timer{CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE)};
    using TimerTicks = std::chrono::duration<LONGLONG, std::ratio<1, 10000000>>;
    LARGE_INTEGER due{};
    due.QuadPart = -std::chrono::duration_cast<TimerTicks>(receive_poll_interval).count();

    std::optional<ReceiveWaitSample> wait;
    while (!stop.stop_requested()) {
        poll(wait);
        const auto started = std::chrono::steady_clock::now();
        if (timer.value && !SetWaitableTimer(timer.value, &due, 0, nullptr, nullptr, FALSE))
            timer.reset();

        DWORD result;
        if (timer.value) {
            const std::array handles{stopped.value, timer.value};
            result = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(),
                                            FALSE, INFINITE);
        } else {
            result = WaitForSingleObject(stopped.value,
                                         static_cast<DWORD>(receive_poll_interval.count()));
        }
        if (result == WAIT_OBJECT_0)
            return;
        if (result == WAIT_FAILED)
            throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                    "Steam receive wait failed");

        wait = ReceiveWaitSample{std::chrono::duration_cast<std::chrono::microseconds>(
                                     std::chrono::steady_clock::now() - started),
                                 timer.value != nullptr};
    }
}

} // namespace steam_tunnel
