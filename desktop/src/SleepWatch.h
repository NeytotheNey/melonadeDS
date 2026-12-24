// The computer's sleep, announced ahead (Linux only, through systemd-logind): the app gets a moment to go quiet first.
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
    };

    ~SleepWatch();

    // Does nothing without a system bus or logind, and on Windows.
    void Start(Hooks hooks);
    // Ends the thread and lets go of a sleep it holds up.
    void Stop();

private:
    void Run();

    Hooks Hook;
    std::thread Handle;
    std::atomic_bool StopRequested = false;
    // an eventfd that ends the thread's wait
    int StopEvent = -1;
};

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

// The longest ring buffer of the sound cards playing now, in ms (ALSA's hw_params under [asoundDir]), 0 without one.
int LongestCardBufferMs(const std::string& asoundDir = "/proc/asound");

}
