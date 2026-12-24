#include "PlayTime.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdio>

namespace Frontend
{

int64_t AwakeNowMs()
{
#ifdef _WIN32
    // steady_clock goes on through a sleep on Windows; this clock doesn't (100 ns units)
    ULONGLONG time = 0;
    QueryUnbiasedInterruptTime(&time);
    return (int64_t)(time / 10000);
#else
    // CLOCK_MONOTONIC, which stands still while the computer sleeps
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

void PlayTimeTracker::Start(const std::string& path)
{
    Stop();
    Path = path;
    HasGame = IsRunning = true;
    RunningSince = LastSave = NowMs();
}

void PlayTimeTracker::Update(bool isRunning)
{
    if (!HasGame)
        return;
    int64_t now = NowMs();
    if (IsRunning)
        Measure(now);
    bool isPausing = IsRunning && !isRunning;
    IsRunning = isRunning;
    RunningSince = now;
    if (now - LastSave >= SAVE_INTERVAL_MS || (isPausing && Unsaved >= MIN_PAUSE_SAVE_MS))
    {
        LastSave = now;
        Save();
    }
}

void PlayTimeTracker::Stop()
{
    if (!HasGame)
        return;
    if (IsRunning)
        Measure(NowMs());
    Save();
    HasGame = IsRunning = false;
}

void PlayTimeTracker::Measure(int64_t now)
{
    Unsaved += now - RunningSince;
    RunningSince = now;
}

void PlayTimeTracker::Save()
{
    if (Unsaved <= 0)
        return;
    int64_t ms = Unsaved;
    Unsaved = 0;
    Add(Path, ms);
}

void PlayTimeStore::Add(const std::string& path, int64_t ms)
{
    {
        std::lock_guard guard(Lock);
        if (IsClosing)
            return;
        Waiting[path] += ms;
    }
    Wake.notify_all();
    if (!Worker.joinable())
        Worker = std::thread([this] { Run(); });
}

void PlayTimeStore::BeginClose(std::chrono::milliseconds limit)
{
    {
        std::lock_guard guard(Lock);
        if (!IsClosing)
            Deadline = std::chrono::steady_clock::now() + limit;
        IsClosing = true;
    }
    Wake.notify_all();
}

bool PlayTimeStore::Close(std::chrono::milliseconds limit)
{
    BeginClose(limit);
    if (Worker.joinable())
        Worker.join();
    std::lock_guard guard(Lock);
    return Waiting.empty();
}

void PlayTimeStore::Run()
{
    constexpr std::chrono::milliseconds CLOSING_RETRY(20);
    bool hasFailed = false;
    std::unique_lock lock(Lock);
    for (;;)
    {
        Wake.wait(lock, [this] { return IsClosing || !Waiting.empty(); });
        if (Waiting.empty())
            return;
        // out of the list while it's written, so a part added meanwhile isn't mixed up with it
        auto [path, ms] = *Waiting.begin();
        Waiting.erase(Waiting.begin());
        lock.unlock();
        bool ok = Write(path, ms);
        lock.lock();
        if (ok)
        {
            hasFailed = false;
            continue;
        }
        Waiting[path] += ms;
        if (!hasFailed)
            fprintf(stderr, "library: can't store play time now, it's tried again\n");
        hasFailed = true;
        if (IsClosing && std::chrono::steady_clock::now() >= Deadline)
            return;
        if (IsClosing)
            Wake.wait_for(lock, CLOSING_RETRY);
        else
            Wake.wait_for(lock, Retry, [this] { return IsClosing; });
    }
}

}
