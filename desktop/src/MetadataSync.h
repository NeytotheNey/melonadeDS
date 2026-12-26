// Metadata and art sync worker; it never runs while a game runs; its steps are in MetadataSync.cpp and the Metadata*.cpp and RomHashes.cpp beside it.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "Http.h"
#include "Metadata.h"

namespace Frontend
{

class Library;
class LibraryDb;
enum class RomSystem;
class Settings;

// Whether the player lets the app download covers and game details, nothing until they've said (download_covers). The setting before it,
// desktop_libretro_thumbnails, counts only when it was turned off.
std::optional<bool> CoversAnswer(const Settings& settings);

class MetadataSync
{
public:
    struct Config
    {
        bool NoSync = false;    // --no-sync: no requests at all this run (ROM hashes and the art on disk still)
        bool SyncNow = false;   // --sync-now: a sync at the start, with the hash library due whatever its age
        // where the requests go (--metadata-base-url, --thumbnails-base-url, --dat-url and the --gba ones point them at a test server)
        std::string RaBase = "https://retroachievements.org";             // dorequest.php and /API/
        std::string MediaBase = "https://media.retroachievements.org";    // /Images/
        std::string ThumbnailsBase = "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Nintendo_DS/master";
        std::string DatUrl = "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/Nintendo%20-%20Nintendo%20DS.dat";
        std::string GbaThumbnailsBase = "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Game_Boy_Advance/master";
        std::string GbaDatUrl = "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/Nintendo%20-%20Game%20Boy%20Advance.dat";
        std::string UserAgent = "melonadeDS-desktop";
        int ApiDelayMs = 500;   // between two API calls, as the app
        int BackoffMs = 60 * 1000; // the first wait after a run that stopped early, doubling (--sync-backoff for tests)
    };

    // waits for a stuck worker as long as it takes, since it uses this object
    ~MetadataSync();

    // loads what library.db and the media folder hold, publishes it to [library], and starts the worker (which waits to be asked)
    void Open(Library& library, const Config& config, const std::string& apiKey, bool covers);
    // Tells the worker to stop and cancels its requests; doesn't wait. Close does it too.
    void Stop();
    // Stops the worker, requests cancelled; false when it's still stuck after [limit] (as Library::Close). A running art clear isn't limited.
    bool Close(std::chrono::milliseconds limit = std::chrono::seconds(2));

    // The Web API key in use ("" for none); a new one starts the sync over (the app's REPLACE) and none stops it
    void SetApiKey(const std::string& key);
    bool HasApiKey() const;
    // The player's answer: only on, a sync makes requests. Off stops the one running, and on starts one.
    void SetCovers(bool on);

    // a sync, unless one is waiting or running (after a scan: the app's KEEP)
    void Request();
    // a sync from the start: one running now stops and starts over (a new key, Refresh metadata, SetCovers: the app's REPLACE)
    void Restart();
    // A game start stops the sync; it restarts when every game has ended (counted).
    void GameStarted();
    void GameEnded();

    // Refresh metadata: refetches rows and art older than two weeks, then syncs from the start.
    void RefreshMetadata();
    // Clear downloaded art: stops the sync and deletes the media folder; the next sync redownloads it.
    void ClearArt();
    // runs on the worker right after a clear removed the media folder (RetroAchievements' badges are in it too); set before Open()
    std::function<void()> OnArtCleared;

    // the key tried with one API_GetGame call (for game 1), on a thread of its own; the result in GetStatus().Test
    enum class KeyTest { Idle, Testing, Valid, Rejected, Failed, Empty };
    void TestKey(const std::string& key);
    void ResetKeyTest();

    struct Status
    {
        bool Off = false;        // --no-sync
        bool CoversOn = false;   // the player said yes to the requests
        bool Running = false;
        bool Waiting = false;    // asked for, but a game is running
        bool RetryLater = false; // stopped early; it tries again later in the run
        std::string Activity;    // what it's doing ("Fetching game details 3 of 20")
        std::string LastStop;    // why the last sync stopped early, when it did ("RetroAchievements rejected the Web API key")
        int64_t LastSync = 0;    // when a sync last ran to its end (ms since 1970), 0 never
        KeyTest Test = KeyTest::Idle;
    };
    Status GetStatus() const;
    // True while a sync runs, is queued, or art is being cleared; false while a game holds it off.
    bool Busy() const;
    // the requests made this run, by kind ("hashlibrary", "API_GetGame", "image", "libretro", "dat"), for the log and the checks
    std::string RequestCounts() const;

private:
    enum class Outcome { Done, NoRequests, RetryLater, Aborted };
    struct ArtTracker;
    struct NotFoundHoldBack;
    struct GameResult;
    struct SystemLists;
    enum class SaveResult { Saved, NotAnImage, Unsupported, Discarded, Failed };

    void Run();
    Outcome RunOnce();
    void HashRoms();
    // false when no ROM has a RetroAchievements hash (nothing asked for)
    bool UpdateHashLibrary(bool force);
    // one system's part of the stored hash library, read again (under Data)
    void LoadHashLibrary(RomSystem system);
    Outcome RetroAchievementsPhase();
    Outcome LibretroPhase();
    // one system's part of it; [slowDown]: the host asked for fewer requests
    Outcome DownloadLibretroArt(SystemLists& lists, bool& slowDown);
    GameResult GetGame(int64_t gameId, const std::string& key, Http::Client& client);
    int FetchBatch(const std::vector<int64_t>& batch, std::map<int64_t, RaGameRow>& rows, NotFoundHoldBack& notFounds);
    void DownloadMissingRaArt(const std::vector<int64_t>& gameIds, ArtTracker& tracker);
    RaGameRow DownloadRaArt(RaGameRow row, ArtTracker& tracker);
    void DownloadRaTitle(const RaGameRow& row, ArtTracker& tracker);
    // the HTTP status (200 with [bytes]), or -100 cancelled, -101 not to be had (too large, a bad path), -102 the host's fault
    int DownloadRaImage(const std::string& imagePath, std::vector<uint8_t>& bytes);
    SaveResult SaveArt(const std::filesystem::path& file, const std::vector<uint8_t>& bytes, int clearCount);
    void StoreGame(const RaGameRow& row);
    void DeleteRaArt(int64_t gameId);
    bool LoadDat(SystemLists& lists);
    bool DownloadDat(SystemLists& lists);
    std::string LibretroNameFor(const LibraryEntry& entry) const;

    // what the library is shown from: built from the caches below and published (at most once a second while a sync runs, unless [now])
    void Publish(bool now);
    bool Aborted() const { return Abort.load() || (Net && Net->Cancelled()); }
    // the RetroAchievements part stopped (the key removed), the rest of the run going on
    bool RaAborted() const { return Aborted() || RaStop.load(); }
    // What a libretro name's art and missing marks go by: the name for the DS, and never a DS one for the GBA.
    static std::string LibretroArtKey(RomSystem system, const std::string& name);
    // Folder name for an art key's art, made safe for Windows; empty if none.
    static std::string LibretroFolderName(const std::string& key);
    // a stamp for a file saved now, which changes with each save, so the menus know to read it again
    uint64_t NewStamp() { return ++StampCounter; }
    // waits [ms], false when the sync was stopped meanwhile
    bool Sleep(int ms);
    void SetActivity(const std::string& text);
    void Count(const char* kind);

    Library* Lib = nullptr;
    LibraryDb* Db = nullptr;
    Config Cfg;
    std::filesystem::path MediaDir;
    std::unique_ptr<Http::Client> Net, TestClient;

    mutable std::mutex Lock;
    std::condition_variable Wake;
    std::thread Worker, Tester;
    bool Stopping = false, WorkerDone = false, Requested = false, Running = false, ClearQueued = false, Clearing = false, ForceHashLibrary = false;
    int RunningGames = 0;
    int RetryAttempts = 0;
    std::chrono::steady_clock::time_point RetryAt {};
    bool RetryPending = false;
    std::atomic<bool> Abort = false, RaStop = false;
    std::atomic<uint64_t> StampCounter = 0;
    std::atomic<int> ClearCount = 0;
    std::string Key;
    bool CoversOn = false;
    std::string Activity, LastStop;
    int64_t LastSync = 0;
    KeyTest Test = KeyTest::Idle;
    std::map<std::string, int> Requests;

    // the caches (under Data)
    mutable std::mutex Data;
    std::mutex SaveLock;
    std::map<int64_t, RaGameRow> Games;
    // the art on disk, with each file's stamp: (game id, kind), and (folder name, kind) with 0 box, 1 title
    std::map<std::pair<int64_t, int>, uint64_t> RaFiles;
    std::map<std::pair<std::string, int>, uint64_t> LibretroFiles;
    std::unordered_map<int64_t, MetadataIndex::RomHashes> Hashes;
    struct DatGame { std::string Name, Region, Serial; };
    // A system's own lists; the two are never mixed, as a DS and a GBA game can share a name or a game code.
    struct SystemLists
    {
        std::string ThumbnailsBase, DatUrl, DatState; // DatState: the DAT's key in sync_state
        std::filesystem::path DatFile;
        std::map<std::string, int64_t> HashLib;
        std::vector<DatGame> DatGames;
        std::unordered_map<std::string, size_t> DatByCrc;            // lowercase CRC32 -> DatGames index
        std::unordered_map<std::string, std::vector<size_t>> DatBySerial;
    };
    std::array<SystemLists, 2> Lists; // by RomSystem
    SystemLists& ListsOf(RomSystem system) { return Lists[(size_t)system]; }
    const SystemLists& ListsOf(RomSystem system) const { return Lists[(size_t)system]; }
    std::chrono::steady_clock::time_point LastPublish {};
    // one publish at a time, built and handed over together, so an older one can't land after a newer one
    std::mutex PublishLock;
    bool PublishPending = false;
};

}
