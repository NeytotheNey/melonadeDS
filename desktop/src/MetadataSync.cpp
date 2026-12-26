#include "MetadataSync.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cstdio>
#include <sstream>
#include <utility>

#include "FileUtil.h"
#include "Library.h"
#include "LibraryDb.h"
#include "MetadataSyncInternal.h"
#include "PosixCompat.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string Lower(std::string text)
{
    for (char& c : text)
        c = (char)tolower((unsigned char)c);
    return text;
}

std::string Trim(const std::string& text)
{
    size_t a = text.find_first_not_of(" \t\r\n"), b = text.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : text.substr(a, b - a + 1);
}

const char* ArtKindName(int kind)
{
    return kind == kArtBox ? "box" : kind == kArtTitle ? "title" : "icon";
}

std::string FormatReleaseDate(const std::string& released, const std::string& granularity)
{
    // YYYY, YYYY-MM or YYYY-MM-DD, then anything that doesn't start with a digit (the app's RELEASE_DATE)
    std::string t = Trim(released);
    auto digits = [&](size_t at, size_t n)
    {
        if (t.size() < at + n)
            return false;
        for (size_t i = at; i < at + n; i++)
        {
            if (!isdigit((unsigned char)t[i]))
                return false;
        }
        return true;
    };
    if (!digits(0, 4))
        return "";
    size_t end = 4;
    int month = 0, day = 0;
    if (t.size() > 4 && t[4] == '-' && digits(5, 2))
    {
        month = atoi(t.substr(5, 2).c_str());
        end = 7;
        if (t.size() > 7 && t[7] == '-' && digits(8, 2))
        {
            day = atoi(t.substr(8, 2).c_str());
            end = 10;
        }
    }
    if (end < t.size() && isdigit((unsigned char)t[end]))
        return "";
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    std::string year = t.substr(0, 4);
    bool hasMonth = month >= 1 && month <= 12, hasDay = day >= 1 && day <= 31;
    if (granularity == "day" && hasMonth && hasDay)
        return std::string(kMonths[month - 1]) + " " + std::to_string(day) + ", " + year;
    if ((granularity == "day" || granularity == "month") && hasMonth)
        return std::string(kMonths[month - 1]) + " " + year;
    return year;
}

std::optional<bool> CoversAnswer(const Settings& settings)
{
    if (settings.Find("download_covers"))
        return settings.GetBool("download_covers", false);
    // on was its default, which nobody was asked about
    if (!settings.GetBool("desktop_libretro_thumbnails", true))
        return false;
    return std::nullopt;
}

void ApplyMetadata(const MetadataIndex& index, LibraryEntry& e)
{
    e.RaGameId = 0;
    e.RaGame = nullptr;
    e.ArtFile = {};
    e.ArtSource = kArtNone;
    e.LibretroName.clear();
    e.Crc32.clear();
    e.RaHashState = kRaHashUnknown;
    if (e.State != LibraryEntry::kRead)
        return;
    auto hashes = index.Hashes.find(e.Id);
    if (hashes != index.Hashes.end() && hashes->second.FileSize == e.FileSize && hashes->second.FileTime == e.FileTime)
        e.Crc32 = hashes->second.Crc32;

    if (e.RaHash.empty())
        e.RaHashState = kRaHashMissing;
    else if (!index.HasHashLibrary[(size_t)e.System])
        e.RaHashState = kRaHashUnknown;
    else
    {
        auto id = index.GameIds.find(Lower(e.RaHash));
        e.RaHashState = id != index.GameIds.end() ? kRaHashMatched : kRaHashUnmatched;
        if (id != index.GameIds.end())
            e.RaGameId = id->second;
    }
    ArtRef raIcon;
    if (e.RaGameId)
    {
        auto game = index.Games.find(e.RaGameId);
        if (game != index.Games.end())
            e.RaGame = game->second;
        auto art = index.RaArt.find(e.RaGameId);
        if (art != index.RaArt.end())
        {
            // box art, else the title screen (the icon, a small badge, only when nothing better is on disk)
            e.ArtFile = !art->second[kArtBox].empty() ? art->second[kArtBox] : art->second[kArtTitle];
            raIcon = art->second[kArtIcon];
            if (!e.ArtFile.empty())
                e.ArtSource = kArtRetroAchievements;
        }
    }
    auto name = index.LibretroNames.find(e.Id);
    if (name != index.LibretroNames.end())
    {
        e.LibretroName = name->second;
        auto art = index.LibretroArt.find(e.Id);
        if (art != index.LibretroArt.end() && e.ArtFile.empty())
        {
            e.ArtFile = !art->second[0].empty() ? art->second[0] : art->second[1];
            if (!e.ArtFile.empty())
                e.ArtSource = kArtLibretro;
        }
    }
    if (e.ArtFile.empty() && !raIcon.empty())
    {
        e.ArtFile = raIcon;
        e.ArtSource = kArtRetroAchievements;
    }
}

void MetadataSync::Open(Library& library, const Config& config, const std::string& apiKey, bool covers)
{
    Lib = &library;
    Db = &library.Database();
    Cfg = config;
    Key = apiKey;
    CoversOn = covers;
    ForceHashLibrary = config.SyncNow;
    Net = std::make_unique<Http::Client>(config.UserAgent);
    MediaDir = (library.ProfileDir() / "media").make_preferred();
    // new files' stamps start past any file time on disk
    StampCounter = (uint64_t)fs::file_time_type::clock::now().time_since_epoch().count();
    fs::path dats = library.ProfileDir() / "libretro";
    Lists = {{{config.ThumbnailsBase, config.DatUrl, "libretro_dat", (dats / "Nintendo - Nintendo DS.dat").make_preferred()},
        {config.GbaThumbnailsBase, config.GbaDatUrl, "libretro_dat_gba", (dats / "Nintendo - Game Boy Advance.dat").make_preferred()}}};

    // what's stored: the hash library, the games, the ROMs' hashes, and the art on disk
    {
        std::lock_guard guard(Data);
        LoadHashLibrary(RomSystem::Ds);
        LoadHashLibrary(RomSystem::Gba);
        Db->LoadGames(Games);
        std::vector<LibraryDb::RomHashRow> hashes;
        Db->LoadRomHashes(hashes);
        for (const LibraryDb::RomHashRow& h : hashes)
            Hashes[h.Id] = {h.Crc32, h.Md5, h.Sha1, h.FileSize, h.FileTime};
        std::error_code ec;
        for (const fs::directory_entry& game : fs::directory_iterator(MediaDir / "ra", ec))
        {
#ifdef _WIN32
            int64_t id = _wtoi64(game.path().filename().c_str());
#else
            int64_t id = _atoi64(game.path().filename().c_str());
#endif
            for (int kind = 0; id > 0 && kind < kArtKinds; kind++)
            {
                fs::path file = game.path() / (std::string(ArtKindName(kind)) + ".png");
                if (fs::is_regular_file(file, ec))
                    RaFiles[{id, kind}] = (uint64_t)fs::last_write_time(file, ec).time_since_epoch().count();
            }
        }
        for (const fs::directory_entry& name : fs::directory_iterator(MediaDir / "libretro", ec))
        {
            for (int kind = 0; kind < 2; kind++)
            {
                fs::path file = name.path() / (std::string(kLibretroKinds[kind]) + ".png");
                if (fs::is_regular_file(file, ec))
                    LibretroFiles[{PathToUtf8(name.path().filename()), kind}] = (uint64_t)fs::last_write_time(file, ec).time_since_epoch().count();
            }
        }
    }
    size_t hashCount = 0, datGames = 0;
    for (SystemLists& lists : Lists)
    {
        LoadDat(lists);
        hashCount += lists.HashLib.size();
        datGames += lists.DatGames.size();
    }
    std::string last = Db->GetState("last_sync");
    LastSync = last.empty() ? 0 : _atoi64(last.c_str());
    printf("metadata: %zu hashes in the hash library, %zu games, %zu RetroAchievements and %zu libretro images on disk, %zu ROM hashes, %s,"
        " %s, covers %s%s\n", hashCount, Games.size(), RaFiles.size(), LibretroFiles.size(), Hashes.size(),
        datGames == 0 ? "no DAT" : (std::to_string(datGames) + " games in the DAT").c_str(), Key.empty() ? "no Web API key" : "a Web API key",
        CoversOn ? "on" : "off", Cfg.NoSync ? ", --no-sync: no requests this run" : "");
    fflush(stdout);
    Publish(true);
    Worker = std::thread([this]
    {
        Run();
        std::lock_guard guard(Lock);
        WorkerDone = true;
        Wake.notify_all();
    });
}

MetadataSync::~MetadataSync()
{
    (void)Close();
    if (Worker.joinable())
        Worker.join();
}

void MetadataSync::Stop()
{
    {
        std::lock_guard guard(Lock);
        Stopping = true;
    }
    Abort = true;
    if (Net)
        Net->Cancel();
    if (TestClient)
        TestClient->Cancel();
    Wake.notify_all();
}

bool MetadataSync::Close(std::chrono::milliseconds limit)
{
    if (!Worker.joinable() && !Tester.joinable())
        return true;
    Stop();
    bool ended = true;
    if (Worker.joinable())
    {
        std::unique_lock lock(Lock);
        ended = Wake.wait_for(lock, limit, [&] { return WorkerDone || Clearing; });
        // the clear is on the profile's own disk, and nothing but it is left to do
        if (ended)
            Wake.wait(lock, [&] { return WorkerDone; });
        else
            fprintf(stderr, "metadata: the sync didn't stop in time (%s); it's left behind\n", Activity.empty() ? "no activity" : Activity.c_str());
    }
    if (ended && Worker.joinable())
        Worker.join();
    if (Tester.joinable())
        Tester.join();
    printf("metadata: requests this run: %s\n", RequestCounts().c_str());
    fflush(stdout);
    return ended;
}

void MetadataSync::SetApiKey(const std::string& key)
{
    bool restart;
    {
        std::lock_guard guard(Lock);
        if (key == Key)
            return;
        Key = key;
        restart = !key.empty();
        // With no key only the RA part stops; hashes, hash library and libretro go on.
        if (!restart)
            RaStop = true;
    }
    printf("metadata: %s\n", key.empty() ? "the Web API key removed" : "a new Web API key");
    fflush(stdout);
    Publish(true);
    if (restart)
        Restart();
}

bool MetadataSync::HasApiKey() const
{
    std::lock_guard guard(Lock);
    return !Key.empty();
}

void MetadataSync::SetCovers(bool on)
{
    {
        std::lock_guard guard(Lock);
        if (CoversOn == on)
            return;
        CoversOn = on;
        if (!on)
        {
            // at once with the answer, so no request starts in between; a try that waits may be held off by a game for long
            RetryPending = false;
            Abort = true;
            Net->Cancel();
        }
    }
    // (off too: the run it starts makes no requests, and takes the place of one that waits to try again)
    Restart();
}

void MetadataSync::Request()
{
    {
        std::lock_guard guard(Lock);
        // as the app's policyForNewGames: a running sync stays as it is, one that waits to try again starts over now
        if (Running)
        {
            printf("metadata: a sync is running: kept as it is\n");
            fflush(stdout);
            return;
        }
        if (RetryPending)
            RetryAttempts = 0;
        Requested = true;
    }
    Wake.notify_all();
}

void MetadataSync::Restart()
{
    {
        std::lock_guard guard(Lock);
        Requested = true;
        RetryAttempts = 0;
        if (Running)
        {
            Abort = true;
            Net->Cancel();
        }
    }
    Wake.notify_all();
}

void MetadataSync::GameStarted()
{
    std::string counts = RequestCounts();
    std::lock_guard guard(Lock);
    RunningGames++;
    printf("metadata: a game started (requests so far: %s)%s\n", counts.c_str(), Running ? ": the sync stops until it ends" : "");
    fflush(stdout);
    // (a key test too)
    if (TestClient && Test == KeyTest::Testing)
        TestClient->Cancel();
    if (Running)
    {
        Abort = true;
        Net->Cancel();
    }
    Wake.notify_all();
}

void MetadataSync::GameEnded()
{
    {
        std::lock_guard guard(Lock);
        RunningGames = std::max(0, RunningGames - 1);
        if (RunningGames > 0)
            return;
        int total = 0;
        for (const auto& [kind, n] : Requests)
            total += n;
        printf("metadata: the game ended (requests so far: %d): a sync is asked for\n", total);
        fflush(stdout);
        // what was stopped for the game, and anything that asked meanwhile (the app enqueues it again with KEEP)
        Requested = true;
    }
    Wake.notify_all();
}

void MetadataSync::RefreshMetadata()
{
    int64_t cutoff = NowMs() - kRefreshAgeMs;
    int games = Db->MarkGamesForRefetch(cutoff);
    int images = Db->ForgetLibretroMissing(cutoff);
    {
        std::lock_guard guard(Data);
        for (auto& [id, row] : Games)
        {
            if (row.FetchedAt <= cutoff)
                row.FetchStatus = RaGameRow::kFailed;
        }
    }
    for (const SystemLists& lists : Lists)
    {
        std::string dat = Db->GetState(lists.DatState);
        if (!dat.empty() && _atoi64(dat.c_str()) <= cutoff)
            Db->SetState(lists.DatState + "_due", "1");
    }
    printf("metadata: refresh: %d games and %d missing libretro images to ask for again\n", games, images);
    fflush(stdout);
    Publish(true);
    Restart();
}

void MetadataSync::ClearArt()
{
    {
        std::lock_guard guard(Lock);
        // or the sync would just put the art back; the next scan starts it again (as the app)
        Requested = false;
        RetryPending = false;
        ClearQueued = true;
        ClearCount++;
        if (Running)
        {
            Abort = true;
            Net->Cancel();
        }
    }
    {
        std::lock_guard guard(Data);
        RaFiles.clear();
        LibretroFiles.clear();
    }
    Publish(true);
    Wake.notify_all();
}

void MetadataSync::TestKey(const std::string& key)
{
    std::string k = Trim(key);
    {
        std::lock_guard guard(Lock);
        if (k.empty())
            k = Key;
        if (k.empty())
        {
            Test = KeyTest::Empty;
            return;
        }
        if (Test == KeyTest::Testing)
            return;
        Test = KeyTest::Testing;
    }
    if (Tester.joinable())
        Tester.join();
    if (!TestClient)
        TestClient = std::make_unique<Http::Client>(Cfg.UserAgent);
    if (Cfg.NoSync)
    {
        std::lock_guard guard(Lock);
        Test = KeyTest::Failed;
        printf("metadata: key test: --no-sync, no request made\n");
        fflush(stdout);
        return;
    }
    TestClient->Resume();
    Tester = std::thread([this, k]
    {
        GameResult r = GetGame(kControlGameId, k, *TestClient);
        KeyTest result = r.Type == GameResult::Ok ? KeyTest::Valid : r.Type == GameResult::InvalidKey ? KeyTest::Rejected
            : r.Type == GameResult::Cancelled ? KeyTest::Idle : KeyTest::Failed;
        printf("metadata: key test: %s\n", result == KeyTest::Valid ? "valid" : result == KeyTest::Rejected ? "rejected"
            : result == KeyTest::Idle ? "cancelled (a game started)" : "failed");
        fflush(stdout);
        std::lock_guard guard(Lock);
        Test = result;
    });
}

void MetadataSync::ResetKeyTest()
{
    std::lock_guard guard(Lock);
    if (Test != KeyTest::Testing)
        Test = KeyTest::Idle;
}

MetadataSync::Status MetadataSync::GetStatus() const
{
    std::lock_guard guard(Lock);
    Status s;
    s.Off = Cfg.NoSync;
    s.CoversOn = CoversOn;
    s.Running = Running;
    s.Waiting = (Requested || RetryPending) && RunningGames > 0;
    s.RetryLater = RetryPending;
    s.Activity = Activity;
    s.LastStop = LastStop;
    s.LastSync = LastSync;
    s.Test = Test;
    return s;
}

bool MetadataSync::Busy() const
{
    std::lock_guard guard(Lock);
    return Running || ClearQueued || (Requested && RunningGames == 0) || Test == KeyTest::Testing;
}

std::string MetadataSync::RequestCounts() const
{
    std::lock_guard guard(Lock);
    std::string out;
    int total = 0;
    for (const auto& [kind, n] : Requests)
    {
        out += (out.empty() ? "" : ", ") + kind + " " + std::to_string(n);
        total += n;
    }
    return std::to_string(total) + (out.empty() ? "" : " (" + out + ")");
}

void MetadataSync::Count(const char* kind)
{
    std::lock_guard guard(Lock);
    Requests[kind]++;
}

void MetadataSync::SetActivity(const std::string& text)
{
    std::lock_guard guard(Lock);
    Activity = text;
}

bool MetadataSync::Sleep(int ms)
{
    std::unique_lock lock(Lock);
    Wake.wait_for(lock, std::chrono::milliseconds(ms), [&] { return Stopping || Abort.load(); });
    return !Stopping && !Abort;
}

void MetadataSync::Run()
{
    std::unique_lock lock(Lock);
    for (;;)
    {
        auto ready = [&]
        {
            return Stopping || ClearQueued || (RunningGames == 0 && (Requested || (RetryPending && std::chrono::steady_clock::now() >= RetryAt)));
        };
        // A retry time counts only while no game runs, so it does not wake the thread over and over.
        if (RetryPending && RunningGames == 0)
            Wake.wait_until(lock, RetryAt, ready);
        else
            Wake.wait(lock, ready);
        // (a clear asked for just before the quit is still done)
        if (Stopping && !ClearQueued)
            return;
        if (ClearQueued)
        {
            ClearQueued = false;
            Clearing = true;
            lock.unlock();
            std::error_code ec;
            uintmax_t removed = RemoveTree(MediaDir, ec);
            printf("metadata: downloaded art cleared (%llu files and folders)%s\n", (unsigned long long)removed,
                ec ? (" with an error: " + ec.message()).c_str() : "");
            fflush(stdout);
            {
                // (an image saved just before the clear, which the folder's removal took too)
                std::lock_guard guard(Data);
                RaFiles.clear();
                LibretroFiles.clear();
            }
            if (OnArtCleared)
                OnArtCleared();
            Publish(true);
            lock.lock();
            Clearing = false;
            continue;
        }
        if (RunningGames > 0)
            continue;
        if (!Requested && !(RetryPending && std::chrono::steady_clock::now() >= RetryAt))
            continue;
        Requested = false;
        RetryPending = false;
        Running = true;
        Abort = false;
        RaStop = false;
        LastStop.clear();
        // under the lock, or it could undo the cancel of a stop that comes right after it
        Net->Resume();
        lock.unlock();
        auto start = std::chrono::steady_clock::now();
        Outcome outcome = Outcome::Aborted;
        try
        {
            outcome = RunOnce();
        }
        catch (const std::exception& e)
        {
            fprintf(stderr, "metadata: the sync stopped: %s\n", e.what());
            outcome = Outcome::RetryLater;
        }
        Publish(true);
        if (outcome == Outcome::Done)
        {
            int64_t now = NowMs();
            Db->SetState("last_sync", std::to_string(now));
            std::lock_guard guard(Lock);
            LastSync = now;
        }
        printf("metadata: sync %s in %.1f s; requests so far: %s\n", outcome == Outcome::Aborted ? "stopped"
            : outcome == Outcome::RetryLater ? "stopped early (it tries again later)" : "done", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(),
            RequestCounts().c_str());
        fflush(stdout);
        lock.lock();
        Running = false;
        Activity.clear();
        if (outcome == Outcome::RetryLater && RetryAttempts + 1 < kMaxRunAttempts)
        {
            // a minute (Config::BackoffMs), doubling
            RetryPending = true;
            RetryAt = std::chrono::steady_clock::now() + std::chrono::milliseconds((int64_t)Cfg.BackoffMs << RetryAttempts);
            RetryAttempts++;
            printf("metadata: run %d of at most %d stopped early; the next in %lld s\n", RetryAttempts, kMaxRunAttempts,
                (long long)(((int64_t)Cfg.BackoffMs << (RetryAttempts - 1)) / 1000));
            fflush(stdout);
        }
        else if (outcome == Outcome::RetryLater)
        {
            printf("metadata: %d runs stopped early in a row: no more until something asks for one\n", kMaxRunAttempts);
            fflush(stdout);
            RetryAttempts = 0;
        }
        else if (outcome != Outcome::Aborted)
            RetryAttempts = 0;
    }
}

MetadataSync::Outcome MetadataSync::RunOnce()
{
    HashRoms();
    if (Aborted())
        return Outcome::Aborted;
    Publish(true);
    bool covers, force = false;
    {
        std::lock_guard guard(Lock);
        covers = CoversOn;
        // (without the player's yes it's kept for the run after one)
        if (covers && !Cfg.NoSync)
            force = std::exchange(ForceHashLibrary, false);
    }
    // the one check before any request
    if (!covers || Cfg.NoSync)
    {
        printf("metadata: %s: no requests\n", Cfg.NoSync ? "--no-sync" : "covers are off");
        fflush(stdout);
        return Outcome::NoRequests;
    }
    if (!UpdateHashLibrary(force) && force)
    {
        // (nothing to look up yet: kept for the sync after the scan)
        std::lock_guard guard(Lock);
        ForceHashLibrary = true;
    }
    if (Aborted())
        return Outcome::Aborted;
    Publish(true);
    Outcome ra = RetroAchievementsPhase();
    if (Aborted())
        return Outcome::Aborted;
    Publish(true);
    Outcome libretro = LibretroPhase();
    if (Aborted())
        return Outcome::Aborted;
    return ra == Outcome::RetryLater || libretro == Outcome::RetryLater ? Outcome::RetryLater : Outcome::Done;
}

void MetadataSync::Publish(bool now)
{
    {
        std::lock_guard guard(Lock);
        auto t = std::chrono::steady_clock::now();
        if (!now && t - LastPublish < std::chrono::seconds(1))
        {
            PublishPending = true;
            return;
        }
        LastPublish = t;
        PublishPending = false;
    }
    // (built and handed over together, so a publish built before a clear can't land after the clear's)
    std::lock_guard order(PublishLock);
    std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
    auto index = std::make_shared<MetadataIndex>();
    {
        std::lock_guard guard(Data);
        for (size_t i = 0; i < Lists.size(); i++)
            index->HasHashLibrary[i] = !Lists[i].HashLib.empty();
        index->Hashes.insert(Hashes.begin(), Hashes.end());
        for (const LibraryEntry& e : *entries)
        {
            if (e.State != LibraryEntry::kRead)
                continue;
            const SystemLists& lists = ListsOf(e.System);
            if (!e.RaHash.empty())
            {
                auto id = lists.HashLib.find(Lower(e.RaHash));
                if (id != lists.HashLib.end())
                {
                    index->GameIds[Lower(e.RaHash)] = id->second;
                    auto game = Games.find(id->second);
                    if (game != Games.end() && !index->Games.count(id->second))
                        index->Games[id->second] = std::make_shared<RaGameRow>(game->second);
                    std::array<ArtRef, kArtKinds> files;
                    for (int kind = 0; kind < kArtKinds; kind++)
                    {
                        auto file = RaFiles.find({id->second, kind});
                        if (file != RaFiles.end())
                            files[kind] = {PathToUtf8(MediaDir / "ra" / std::to_string(id->second) / (std::string(ArtKindName(kind)) + ".png")),
                                file->second};
                    }
                    index->RaArt[id->second] = files;
                }
            }
            if (!lists.DatGames.empty())
            {
                std::string name = LibretroNameFor(e);
                if (!name.empty())
                {
                    index->LibretroNames[e.Id] = name;
                    std::string folder = LibretroFolderName(LibretroArtKey(e.System, name));
                    std::array<ArtRef, 2> files;
                    for (int kind = 0; kind < 2 && !folder.empty(); kind++)
                    {
                        auto file = LibretroFiles.find({folder, kind});
                        if (file != LibretroFiles.end())
                            files[kind] = {PathToUtf8(MediaDir / "libretro" / PathFromUtf8(folder) / (std::string(kLibretroKinds[kind]) + ".png")),
                                file->second};
                    }
                    index->LibretroArt[e.Id] = files;
                }
            }
        }
    }
    Lib->SetMetadata(index);
}

}
