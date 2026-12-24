// Measures how long the running game is unpaused, as the app's PlayTimeTracker.kt; UI thread only.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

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

// Stores play time on a thread of its own; what can't be stored now is kept for its game and tried again.
class PlayTimeStore
{
public:
    // [write] stores a part, all or nothing, and says whether it did
    explicit PlayTimeStore(std::function<bool(const std::string& path, int64_t ms)> write,
        std::chrono::milliseconds retry = std::chrono::seconds(2)) : Write(std::move(write)), Retry(retry) {}
    ~PlayTimeStore() { (void)Close(std::chrono::milliseconds(0)); }

    // doesn't wait for the write
    void Add(const std::string& path, int64_t ms);
    // From now on nothing is added, and what is left is tried until [limit] at most; doesn't wait. A second one changes nothing.
    void BeginClose(std::chrono::milliseconds limit);
    // Waits for that, begun now if it wasn't, and ends the thread; false when some play time is lost.
    bool Close(std::chrono::milliseconds limit);

private:
    void Run();

    std::function<bool(const std::string&, int64_t)> Write;
    std::chrono::milliseconds Retry;
    std::mutex Lock;
    std::condition_variable Wake;
    // the rest under Lock, but for Worker, which is the UI thread's
    std::map<std::string, int64_t> Waiting;
    bool IsClosing = false;
    std::chrono::steady_clock::time_point Deadline;
    std::thread Worker;
};

}
