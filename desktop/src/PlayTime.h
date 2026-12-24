// Measures how long the running game is unpaused, as the app's PlayTimeTracker.kt; UI thread only.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace Frontend
{

// Milliseconds that don't go on while the computer sleeps, from any start.
int64_t AwakeNowMs();

class PlayTimeTracker
{
public:
    // a shorter unsaved time waits for the next save, as each quick save or menu pauses the game
    static constexpr int64_t MIN_PAUSE_SAVE_MS = 30 * 1000;
    // the most play time a killed process loses during play
    static constexpr int64_t SAVE_INTERVAL_MS = 5 * 60 * 1000;

    // [add] gets each part of a game's play time once
    PlayTimeTracker(std::function<int64_t()> nowMs, std::function<void(const std::string& path, int64_t ms)> add)
        : NowMs(std::move(nowMs)), Add(std::move(add)) {}

    // [path] has started, unpaused
    void Start(const std::string& path);
    // each pass of the main loop: whether the game runs now
    void Update(bool isRunning);
    void Stop();

private:
    void Measure(int64_t now);
    void Save();

    std::function<int64_t()> NowMs;
    std::function<void(const std::string&, int64_t)> Add;
    std::string Path;
    bool HasGame = false, IsRunning = false;
    int64_t RunningSince = 0, LastSave = 0;
    // measured before RunningSince, but not handed over yet
    int64_t Unsaved = 0;
};

}
