// The computer's sleep, announced ahead (systemd-logind on Linux, WM_POWERBROADCAST on Windows): the app gets a moment to go quiet first.
// And on Windows its shutdown or a sign-out (WM_ENDSESSION), which waits for the app's end; on Linux that's SIGTERM, SDL's SDL_QUIT.
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace Frontend
{

class SleepWatch
{
public:
    // all called on the watch's thread
    struct Hooks
    {
        std::function<void()> OnSleep;
        // asked every few milliseconds after OnSleep; the computer sleeps once it says true, or after MAX_HOLD
        std::function<bool()> IsReady;
        std::function<void()> OnWake;
        // Windows: the process is ended after Stop(), or after MAX_SESSION_END_HOLD
        std::function<void()> OnSessionEnd = {};
    };

    ~SleepWatch();

    // Does nothing without a system bus or logind (Linux).
    void Start(Hooks hooks);
    // Ends the thread and lets go of a sleep or a shutdown it holds up.
    void Stop();

#ifdef _WIN32
    // the class of the watch's own hidden window, which gets the messages
    static constexpr const wchar_t* WINDOW_CLASS = L"melonadeDS sleep watch";
#endif

private:
    void Run();

    Hooks Hook;
    std::thread Handle;
    std::atomic_bool StopRequested = false;
#ifdef _WIN32
    // an event that ends the thread's wait
    void* StopEvent = nullptr;
#else
    // an eventfd that ends the thread's wait
    int StopEvent = -1;
#endif
};

#ifndef _WIN32
// The watch without the bus: what logind's messages do (Linux). On the watch's thread.
struct SleepSession
{
    const SleepWatch::Hooks& Hooks;
    const std::atomic_bool& StopRequested;
    // asks logind for the lock, which comes with OnLock later
    std::function<void()> RequestLock;
    // logind's delay lock; the sleep waits until it's closed
    int LockFd = -1;
    bool IsAsleep = false;

    ~SleepSession() { Unlock(); }

    void OnLock(int fd);
    void OnPrepareForSleep(bool isStarting);
    // logind came or went; without it no signal says that the computer is awake
    void OnLogind(bool isThere);

private:
    void Unlock();
    void Sleep();
    void Wake();
};
#endif

// The longest ring buffer of the sound cards playing now, in ms (ALSA's hw_params under [asoundDir]), 0 without one.
int LongestCardBufferMs(const std::string& asoundDir = "/proc/asound");

}
