#include "PlayTime.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <chrono>
#endif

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

}
