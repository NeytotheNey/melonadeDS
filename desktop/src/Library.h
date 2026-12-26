// Library: scans ROM folders on a worker thread into library.db; the UI thread reads a snapshot.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "LibraryDb.h"
#include "Metadata.h"
#include "PlayTime.h"
#include "RomConfig.h"
#include "RomFile.h"

namespace Frontend
{

struct LibraryEntry
{
    // what a row of the database holds
    enum Status { kRead = 0, kNotRom = 1, kNotRead = 2, kFailed = 3 };
    int64_t Id = 0;            // the row's id, kept when the file is read again (negative: a row the database couldn't store)
    std::string Path;          // the file, absolute (UTF-8)
    std::string Entry;         // the ROM inside a zip or 7z; empty for a plain file (and for an archive not read yet)
    uint64_t FileSize = 0;     // the file's size on disk
    int64_t FileTime = 0;      // its last write time (FILETIME, 100 ns since 1601)
    // Skip reasons: kNotRom (hidden), kNotRead (online-only file), kFailed (rescanned next time).
    int State = kRead;
    RomSystem System = RomSystem::Ds; // by the ROM's ending; Ds too for an archive not read yet
    uint64_t RomSize = 0;      // the ROM's own size (an archive's entry uncompressed)
    std::string GameCode, Region, HeaderTitle, Title, Developer, RaHash;
    int TitleLanguage = -1;    // the banner language asked for when it was read
    bool DsiWare = false;
    std::shared_ptr<const std::vector<uint8_t>> Icon; // 32 x 32 RGBA, null without one
    int64_t ScannedAt = 0;
    // false for a row an older build stored, whose hash may come from a short read or which may be a GBA game: the next scan reads the file again
    bool ReadChecked = true;

    // for the menus
    std::string FileName;      // the file's name (the archive's for a ROM in one)
    int64_t LastPlayed = 0;    // ms since 1970, 0 when never played
    int64_t PlayTime = 0;      // ms in all, without the time it was paused
    uint32_t Tint = 0;         // the icon's average color (RGBA), 0 without an icon
    uint32_t GameTint = 0;     // the game's color in the menus (RGBA), as the app picks it (ui/GameTint.h)
    RomConfig Config;          // the game's own settings (rom_config)
    std::string SaveClash;     // the file name of a game for the other system that would use the same .sav, empty without one

    // Fields filled in from the metadata sync (RA game, hash, art files, No-Intro name, CRC32).
    int64_t RaGameId = 0;
    int RaHashState = kRaHashUnknown;
    std::shared_ptr<const RaGameRow> RaGame;
    ArtRef ArtFile;
    int ArtSource = kArtNone;
    std::string LibretroName, Crc32;

    // Display name: settings name, else banner title, else RA title, else file name.
    std::string Name() const;
    // a banner title was read (otherwise there's nothing but the file: "No metadata")
    bool HasMetadata() const { return !Title.empty(); }
    bool IsArchive() const;
    // read, and a game the metadata sync knows about
    bool IsDsGame() const { return State == kRead && System == RomSystem::Ds; }
};

class Library
{
public:
    // waits for a stuck worker as long as it takes, since it uses this object
    ~Library();

    // the database in [profileDir], its rows loaded, and the worker started. [banner language]: BannerLanguage()
    void Open(const std::filesystem::path& profileDir, int bannerLanguage);
    // Tells the worker to stop and gives the last play time [playTimeLimit] from now; doesn't wait. Close does it too.
    void Stop(std::chrono::milliseconds playTimeLimit = std::chrono::seconds(1));
    // False when the worker is still stuck in a file system call after [limit]: it may still use this object and what it calls.
    bool Close(std::chrono::milliseconds limit = std::chrono::seconds(2));

    // Folders to scan from the next scan on; [forRun] hides, not deletes, rows of other folders.
    void SetFolders(const std::vector<std::string>& folders, bool forRun);
    std::vector<std::string> Folders() const;
    // a scan, queued on the worker (one already queued covers it)
    void Rescan();
    // the first scan of the run, once: when the library is first shown, so a game started from the command line doesn't scan
    void EnsureScanned();

    struct Progress
    {
        bool Scanning = false;   // a scan is queued or running
        bool Scanned = false;    // one has finished this run
        int Found = 0, Done = 0; // files found in the folders, and looked at so far
        std::string Current;     // the file being read
        bool Preparing = false;  // a game is being unpacked
        std::string PreparingName;
    };
    Progress GetProgress() const;
    // the list as the worker last published it (the ROMs in the current folders, kNotRom rows left out), and a number that changes with it
    std::shared_ptr<const std::vector<LibraryEntry>> Entries() const;
    uint64_t Generation() const { return Gen.load(); }
    // a scan or an unpack is queued or running (what --ui-script's wait-scan waits for)
    bool Busy() const;

    // a game booted from [path] (the archive's path for one in an archive): its last-played time now, in play_history
    void MarkPlayed(const std::string& path);
    // [ms] more play time for the game at [path], shown at once and stored without waiting; UI thread
    void AddPlayTime(const std::string& path, int64_t ms);
    // Stores a game's own settings by ConfigKey; false if the database could not store them.
    static std::string ConfigKey(const std::string& raHash, const std::string& path);
    static std::string ConfigKey(const LibraryEntry& e) { return ConfigKey(e.RaHash, e.Path); }
    RomConfig GetConfig(const std::string& key) const;
    bool SetConfig(const std::string& key, const RomConfig& config);

    // Returns the game's RA hash and DSiWare flag, from the list (a row of [romFile]'s system) or read from [romFile].
    struct Identity
    {
        std::string RaHash;
        bool DsiWare = false;
        bool Read = false; // known: from the list, or [romFile] was read whole (not known: a ReadChecked = false row's, or empty)
    };
    Identity IdentityFor(const std::string& path, const std::string& romFile);

    // the absolute, normalized form paths are stored in (a drive's root keeps its backslash: "E:\")
    static std::string NormalizePath(const std::string& path);
    // the same folder, however it's written
    static bool SameFolder(const std::string& a, const std::string& b);

    // Returns the ROM file to boot for [path]; archives are unpacked to rom-cache and [done] runs on the UI thread.
    void Prepare(const std::string& path, std::function<void(const std::string& file, const std::string& error)> done);
    // Drops the archives still waiting to be unpacked and stops the one being unpacked, whose [done] still runs.
    void CancelPrepares();
    // the same as Prepare, on the calling thread (the command line's game)
    std::string PrepareNow(const std::string& path, std::string& error);

    // runs a task on the UI thread (main.cpp sets it: the event messenger's Post)
    std::function<void(std::function<void()>)> PostToUi;
    // the game the library's focus was on last, by id, so the library can go back to it after a game
    int64_t LastFocused = 0;

    // Puts the metadata sync's results into entries from the next publish; any thread.
    void SetMetadata(std::shared_ptr<const MetadataIndex> index, bool libretro);
    // runs on the worker after each scan (main.cpp: the metadata sync is asked for)
    std::function<void()> OnScanDone;
    // the database, which the metadata sync shares (its calls take its own lock)
    LibraryDb& Database() { return Db; }
    const std::filesystem::path& ProfileDir() const { return Profile; }

private:
    void Run();
    void Scan();
    // a prepare queued while a scan runs, between two of its files
    void RunPrepares();
    void Publish();
    std::string PrepareFile(const std::string& path, std::string& error);
    // The settings of a file whose key changed when it was read again; [to]'s own win, and false leaves everything as it was.
    bool MoveConfig(const std::string& from, const std::string& to);
    // [key] lowercased, or the one that took its place this run (under Lock)
    std::string CurrentKey(const std::string& key) const;

    LibraryDb Db;
    // UI thread: Close said what it had to
    bool HasClosed = false;
    PlayTimeStore PlayTimes {[this](const std::string& path, int64_t ms) { return Db.AddPlayTime(path, ms); }};
    std::filesystem::path Profile, CacheDir;
    // (under Lock)
    std::shared_ptr<const MetadataIndex> Meta;
    bool MetaLibretro = true;
    int Language = 1;

    mutable std::mutex Lock;
    std::condition_variable Wake;
    std::thread Worker;
    // set by Close(): the scan and an unpack stop at the next file, directory or block of data they read
    std::atomic<bool> Stopping = false;
    // stops the unpack that runs, set with Stopping or by CancelPrepares (cleared under Lock)
    std::atomic<bool> StopPrepare = false;
    // the worker is past its last use of this object but for Lock and Wake (under Lock)
    bool WorkerDone = false;
    bool ScanQueued = false, ScanRunning = false, FirstScanAsked = false;
    struct PrepareJob { std::string Path; std::function<void(const std::string&, const std::string&)> Done; };
    std::deque<PrepareJob> Prepares;
    std::vector<std::string> FolderList;
    bool FoldersForRun = false;
    Progress State;
    std::shared_ptr<const std::vector<LibraryEntry>> Snapshot = std::make_shared<std::vector<LibraryEntry>>();
    std::atomic<uint64_t> Gen = 1;

    // [change] on the play history of the file at [norm], in Plays and in the published list
    void ChangePlays(const std::string& norm, const std::function<void(PlayRow&)>& change);

    // the worker's own copy of every row (Publish reads it under Lock), and the play history (under Lock)
    std::vector<LibraryEntry> Rows;
    std::map<std::string, PlayRow> Plays;
    // the new keys of files whose key changed this run, for a running game or an open menu that still has the old one (under Lock)
    std::map<std::string, std::string> MovedKeys;
    // the games' own settings, by ConfigKey (under Lock)
    std::map<std::string, RomConfig> Configs;
    // ids for rows the database couldn't store, unique for the run
    int64_t NextTempId = -1;
};

}
