#include "SleepWatch.h"

#include <chrono>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <glob.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>

#include "MonotonicClock.h"
#endif

namespace Frontend
{

namespace
{

#ifdef _WIN32
// Windows waits about 2 s for the answer, and SleepHold holds a save back at 1.9 s
constexpr auto MAX_HOLD = std::chrono::milliseconds(1950);
// it gives 5 s at a shutdown, then it may end the process
constexpr auto MAX_SESSION_END_HOLD = std::chrono::milliseconds(4500);
#else
// logind itself stops waiting after 5 s by default
constexpr auto MAX_HOLD = std::chrono::milliseconds(2000);
#endif
constexpr auto READY_POLL = std::chrono::milliseconds(5);

// the sleep waits as long as this doesn't return
void HoldUntilReady(const SleepWatch::Hooks& hooks, const std::atomic_bool& stopRequested)
{
    auto start = std::chrono::steady_clock::now();
    auto held = [&] { return std::chrono::steady_clock::now() - start; };
    bool isReady = false;
    while (!stopRequested && !(isReady = hooks.IsReady()) && held() < MAX_HOLD)
        std::this_thread::sleep_for(READY_POLL);
    printf("sleep: the computer may sleep after %d ms%s\n", (int)std::chrono::duration_cast<std::chrono::milliseconds>(held()).count(),
        isReady ? "" : ", without waiting longer for the game");
    fflush(stdout);
}

void CallOnWake(const SleepWatch::Hooks& hooks)
{
    printf("sleep: the computer is awake\n");
    fflush(stdout);
    hooks.OnWake();
}

}

SleepWatch::~SleepWatch()
{
    Stop();
}

#ifdef _WIN32

namespace
{

// this long after a suspend message without one for the wake, the computer is awake: a sleeping one runs no timer
constexpr UINT NO_WAKE_MESSAGE_MS = 30000;

// what the window's messages do, on the watch's thread
struct PowerSession
{
    const SleepWatch::Hooks& Hooks;
    const std::atomic_bool& StopRequested;
    bool IsAsleep = false;

    void OnSuspend(HWND window)
    {
        // the broadcast and the registration each bring one
        if (IsAsleep)
            return;
        IsAsleep = true;
        Hooks.OnSleep();
        HoldUntilReady(Hooks, StopRequested);
        // without the timer only the message ends the sleep
        (void)SetTimer(window, 1, NO_WAKE_MESSAGE_MS, nullptr);
    }
    void OnResume(HWND window)
    {
        if (!IsAsleep)
            return;
        IsAsleep = false;
        KillTimer(window, 1);
        CallOnWake(Hooks);
    }
    // the process may be ended any time after this returns
    void OnSessionEnd() const
    {
        printf("sleep: Windows is shutting down or signing out\n");
        fflush(stdout);
        Hooks.OnSessionEnd();
        auto until = std::chrono::steady_clock::now() + MAX_SESSION_END_HOLD;
        while (!StopRequested && std::chrono::steady_clock::now() < until)
            std::this_thread::sleep_for(READY_POLL);
    }
};

LRESULT CALLBACK OnWindowMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* session = reinterpret_cast<PowerSession*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_CLOSE)
        return 0; // taskkill closes every window of a program, and this one goes with the watch
    // WM_QUERYENDSESSION gets its yes from DefWindowProc, and a shutdown called off changes nothing
    if (session && message == WM_ENDSESSION && wParam)
    {
        session->OnSessionEnd();
        return 0;
    }
    if (!session || (message != WM_POWERBROADCAST && message != WM_TIMER))
        return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_POWERBROADCAST && wParam == PBT_APMSUSPEND)
        session->OnSuspend(window);
    else if (message == WM_TIMER || wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND)
        session->OnResume(window);
    return TRUE;
}

}

void SleepWatch::Start(Hooks hooks)
{
    if (Handle.joinable())
        return;
    StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!StopEvent)
    {
        fprintf(stderr, "sleep: not watched (error %lu)\n", GetLastError());
        return;
    }
    Hook = std::move(hooks);
    StopRequested = false;
    Handle = std::thread([this] { Run(); });
}

void SleepWatch::Stop()
{
    if (!Handle.joinable())
        return;
    StopRequested = true;
    SetEvent(StopEvent);
    Handle.join();
    CloseHandle(StopEvent);
    StopEvent = nullptr;
}

void SleepWatch::Run()
{
    PowerSession session {Hook, StopRequested};
    WNDCLASSEXW windowClass {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = OnWindowMessage;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = WINDOW_CLASS;
    // a window of its own, as the hold would block the UI thread, which saves meanwhile; not a message-only one, which gets no broadcasts
    HWND window = RegisterClassExW(&windowClass)
        ? CreateWindowExW(WS_EX_TOOLWINDOW, WINDOW_CLASS, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, windowClass.hInstance, nullptr) : nullptr;
    if (!window)
    {
        fprintf(stderr, "sleep: not watched (error %lu)\n", GetLastError());
        UnregisterClassW(WINDOW_CLASS, windowClass.hInstance);
        return;
    }
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&session));
    // modern standby only tells programs that ask
    HPOWERNOTIFY registration = RegisterSuspendResumeNotification(window, DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!registration)
        fprintf(stderr, "sleep: modern standby isn't watched (error %lu)\n", GetLastError());
    HANDLE stop = StopEvent;
    while (MsgWaitForMultipleObjects(1, &stop, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
    }
    if (registration)
        UnregisterSuspendResumeNotification(registration);
    DestroyWindow(window);
    UnregisterClassW(WINDOW_CLASS, windowClass.hInstance);
}

int LongestCardBufferMs(const std::string& asoundDir) { return 0; }

#else

namespace
{

const char* const DESTINATION = "org.freedesktop.login1";
const char* const OBJECT_PATH = "/org/freedesktop/login1";
const char* const INTERFACE = "org.freedesktop.login1.Manager";
// more than any sound card's buffer: a value past it isn't one
constexpr int MAX_CARD_BUFFER_MS = 2000;

struct BusClose
{
    // without a flush, which waits for a bus that doesn't answer
    void operator()(sd_bus* bus) const { sd_bus_close_unref(bus); }
};
using Bus = std::unique_ptr<sd_bus, BusClose>;

int OnLocked(sd_bus_message* reply, void* userdata, sd_bus_error* error)
{
    int fd = -1;
    // without the lock (no logind, or it says no) the game still pauses, as far as it gets before the sleep
    if (sd_bus_message_is_method_error(reply, nullptr) || sd_bus_message_read(reply, "h", &fd) <= 0)
    {
        const sd_bus_error* reason = sd_bus_message_get_error(reply);
        printf("sleep: no lock from logind, so a sleep isn't held up (%s)\n", reason && reason->message ? reason->message : "unexpected reply");
        fflush(stdout);
        return 0;
    }
    // the message owns its descriptor
    static_cast<SleepSession*>(userdata)->OnLock(fcntl(fd, F_DUPFD_CLOEXEC, 3));
    return 0;
}

int OnPrepareForSleep(sd_bus_message* message, void* userdata, sd_bus_error* error)
{
    int isStarting = 0;
    if (sd_bus_message_read(message, "b", &isStarting) > 0)
        static_cast<SleepSession*>(userdata)->OnPrepareForSleep(isStarting);
    return 0;
}

int OnOwnerChanged(sd_bus_message* message, void* userdata, sd_bus_error* error)
{
    const char* name = nullptr;
    const char* oldOwner = nullptr;
    const char* newOwner = nullptr;
    if (sd_bus_message_read(message, "sss", &name, &oldOwner, &newOwner) > 0)
        static_cast<SleepSession*>(userdata)->OnLogind(newOwner[0] != '\0');
    return 0;
}

// until the bus has something to do or [stopEvent] is set
void WaitForBus(sd_bus* bus, int stopEvent)
{
    uint64_t untilUsec = UINT64_MAX;
    int events = sd_bus_get_events(bus);
    if (events < 0 || sd_bus_get_timeout(bus, &untilUsec) < 0)
        return; // the bus is gone, which the next sd_bus_process says
    int timeoutMs = -1;
    if (untilUsec != UINT64_MAX)
    {
        int64_t leftMs = ((int64_t)untilUsec - monotonicNanos() / 1000) / 1000 + 1;
        timeoutMs = (int)std::clamp<int64_t>(leftMs, 0, 60000);
    }
    pollfd fds[2] = {{sd_bus_get_fd(bus), (short)events, 0}, {stopEvent, POLLIN, 0}};
    (void)poll(fds, 2, timeoutMs); // a failed wait shows as a failed process next pass
}

}

void SleepSession::Unlock()
{
    if (LockFd >= 0)
        close(LockFd);
    LockFd = -1;
}

void SleepSession::OnLock(int fd)
{
    Unlock();
    LockFd = fd;
    // one that comes once the sleep is announced would only hold it up
    if (IsAsleep)
        Unlock();
}

void SleepSession::OnPrepareForSleep(bool isStarting)
{
    if (isStarting == IsAsleep)
        return;
    if (isStarting)
    {
        Sleep();
        return;
    }
    Wake();
    RequestLock();
}

void SleepSession::OnLogind(bool isThere)
{
    if (IsAsleep)
        Wake();
    if (isThere)
        RequestLock();
}

void SleepSession::Sleep()
{
    IsAsleep = true;
    Hooks.OnSleep();
    if (LockFd >= 0)
        HoldUntilReady(Hooks, StopRequested);
    Unlock();
}

void SleepSession::Wake()
{
    IsAsleep = false;
    CallOnWake(Hooks);
}

void SleepWatch::Start(Hooks hooks)
{
    if (Handle.joinable())
        return;
    StopEvent = eventfd(0, EFD_CLOEXEC);
    if (StopEvent < 0)
    {
        fprintf(stderr, "sleep: not watched (%s)\n", strerror(errno));
        return;
    }
    Hook = std::move(hooks);
    StopRequested = false;
    Handle = std::thread([this] { Run(); });
}

void SleepWatch::Stop()
{
    if (!Handle.joinable())
        return;
    StopRequested = true;
    uint64_t one = 1;
    (void)!write(StopEvent, &one, sizeof(one)); // can't fail: the counter is far from full
    Handle.join();
    close(StopEvent);
    StopEvent = -1;
}

void SleepWatch::Run()
{
    sd_bus* opened = nullptr;
    int r = sd_bus_open_system(&opened);
    Bus bus(opened);
    SleepSession session {Hook, StopRequested, nullptr};
    auto requestLock = [&]
    {
        // answered in the loop, so a logind that hangs blocks nothing; a failure leaves it without the lock
        (void)sd_bus_call_method_async(opened, nullptr, DESTINATION, OBJECT_PATH, INTERFACE, "Inhibit", OnLocked, &session, "ssss", "sleep",
            "melonadeDS", "Pausing the game and its sound", "delay");
    };
    session.RequestLock = requestLock;
    if (r >= 0)
        r = sd_bus_match_signal_async(opened, nullptr, DESTINATION, OBJECT_PATH, INTERFACE, "PrepareForSleep", OnPrepareForSleep, nullptr, &session);
    if (r >= 0)
        r = sd_bus_add_match_async(opened, nullptr, "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',"
            "member='NameOwnerChanged',arg0='org.freedesktop.login1'", OnOwnerChanged, nullptr, &session);
    if (r >= 0)
        requestLock();
    while (r >= 0 && !StopRequested)
    {
        r = sd_bus_process(opened, nullptr);
        if (r == 0)
            WaitForBus(opened, StopEvent);
    }
    if (r < 0)
    {
        printf("sleep: not watched (%s)\n", strerror(-r));
        fflush(stdout);
        session.OnLogind(false);
    }
}

int LongestCardBufferMs(const std::string& asoundDir)
{
    int longestMs = 0;
    glob_t files {};
    // "closed", or lines such as "rate: 48000 (48000/1)" and "buffer_size: 32768" (frames)
    if (glob((asoundDir + "/card*/pcm*p/sub*/hw_params").c_str(), 0, nullptr, &files) == 0)
    {
        for (size_t i = 0; i < files.gl_pathc; i++)
        {
            std::ifstream file(files.gl_pathv[i]);
            std::string line;
            int64_t rate = 0, frames = 0;
            while (std::getline(file, line))
            {
                if (line.rfind("rate: ", 0) == 0)
                    rate = atoi(line.c_str() + 6);
                else if (line.rfind("buffer_size: ", 0) == 0)
                    frames = atoi(line.c_str() + 13);
            }
            if (rate > 0 && frames > 0)
                longestMs = (int)std::max<int64_t>(longestMs, std::min<int64_t>(frames * 1000 / rate, MAX_CARD_BUFFER_MS));
        }
    }
    globfree(&files);
    return longestMs;
}

#endif

}
