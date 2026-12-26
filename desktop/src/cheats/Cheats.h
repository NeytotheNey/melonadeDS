// The cheat database for the UI thread: a worker reads and changes it in order, and another thread imports files.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "CheatDb.h"
#include "CheatModel.h"

namespace Frontend
{

struct CheatImportResult
{
    enum class Kind { Done, Cancelled, Failed } Outcome = Kind::Failed;
    size_t Games = 0, Cheats = 0;
    std::string Error;
};

// Reads the .xml or .dat database at [path] into [file], replacing what was imported before; any thread, and [isCancelled] stops it.
CheatImportResult ImportCheatFile(const std::filesystem::path& path, const std::filesystem::path& file, const std::atomic<bool>& isCancelled,
    const std::function<void(const std::string& game, float progress)>& onProgress);

struct GbaCheatImport
{
    enum class Kind { Done, FolderExists, Empty, Unsupported, TooLarge, ReadFailed, WriteFailed } Outcome = Kind::ReadFailed;
    size_t Cheats = 0, Skipped = 0;
    std::string Folder;
};
// Adds the .cheats or .cht file at [path] to [rom]'s own cheats, all off, in a new folder with the file's name; on the database's worker.
GbaCheatImport ImportGbaCheatFile(CheatDb& db, const std::filesystem::path& path, const CheatRom& rom);

class Cheats
{
public:
    // waits for the threads as long as it takes, since they use this object
    ~Cheats();

    // cheats.db in [profileDir], opened on the worker
    void Open(const std::filesystem::path& profileDir);
    // Tells the threads to stop and cancels an import; doesn't wait. Close does it too.
    void Stop();
    // false when a thread is still stuck in a file system call after [limit] and may still use this object
    bool Close(std::chrono::milliseconds limit = std::chrono::seconds(2));

    // Everything below is for the UI thread, where each [done] runs too.

    // [ask] on the worker, after what was asked before
    template <class T>
    void Ask(std::function<T(CheatDb&)> ask, std::function<void(T)> done)
    {
        Queue([this, ask = std::move(ask), done = std::move(done)](CheatDb& db)
        {
            PostToUi([done, answer = ask(db)]() mutable { done(std::move(answer)); });
        });
    }
    // a change, after which Changes() is another number and OnChanged runs
    void Change(std::function<bool(CheatDb&)> change, std::function<void(bool isOk)> done = {});
    uint32_t Changes() const { return ChangeCount; }
    // The codes that are on for [rom], at once and beside the worker, so without the changes it still has to make; none when they can't be read.
    std::optional<std::vector<std::string>> EnabledCodesNow(const CheatRom& rom) const;

    struct ImportStatus
    {
        bool IsRunning = false;
        float Progress = 0;
        std::string Game;
    };
    // false while one runs
    bool StartImport(const std::string& path);
    void CancelImport() { IsImportCancelled = true; }
    ImportStatus GetImport() const;

    // main.cpp sets these: the event messenger's Post, what follows a change, and the import's end
    std::function<void(std::function<void()>)> PostToUi;
    std::function<void()> OnChanged = [] {};
    std::function<void(const CheatImportResult&)> OnImportDone = [](const CheatImportResult&) {};

private:
    using Job = std::function<void(CheatDb&)>;

    void Queue(Job job);
    void Work();
    void RunImport(const std::filesystem::path& path);
    void Changed();

    std::filesystem::path File;
    mutable std::mutex Lock;
    std::condition_variable Wake;
    // under Lock
    std::deque<Job> Jobs;
    bool IsStopping = false, IsWorkerDone = true, IsImporterDone = true;
    ImportStatus Import;

    std::thread Worker, Importer;
    std::atomic<bool> IsImportCancelled = false;
    uint32_t ChangeCount = 0;
};

}
