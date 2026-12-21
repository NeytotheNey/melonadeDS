#include "MetadataSync.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>
#include <utility>

#include "ArtImage.h"
#include "FileUtil.h"
#include "Library.h"
#include "LibraryDb.h"
#include "MetadataArtRules.h"
#include "MetadataSyncInternal.h"
#include "PosixCompat.h"
#include "Settings.h"
#include "picojson/picojson.h"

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

namespace
{

// libretro's thumbnail names: the No-Intro name with each of &*/:`<>?\|" made a _
std::string LibretroFileName(const std::string& name)
{
    std::string out = name;
    for (char& c : out)
    {
        if (strchr("&*/:`<>?\\|\"", c))
            c = '_';
    }
    return out;
}

uint32_t Fnv32(const std::string& text)
{
    uint32_t h = 2166136261u;
    for (unsigned char c : text)
        h = (h ^ c) * 16777619u;
    return h;
}

}

std::string MetadataSync::LibretroFolderName(const std::string& name)
{
    // Makes a Windows-safe folder name: strips bad characters and reserved names, appends the name's hash.
    std::string out = LibretroFileName(name);
    for (char& c : out)
    {
        if ((unsigned char)c < 0x20 || c == 0x7f)
            c = '_';
    }
    size_t lead = out.find_first_not_of(' ');
    out.erase(0, lead == std::string::npos ? out.size() : lead);
    while (!out.empty() && (out.back() == '.' || out.back() == ' '))
        out.pop_back();
    // at most 120 bytes, cut on a UTF-8 character's start
    if (out.size() > 120)
    {
        size_t cut = 120;
        while (cut > 0 && ((unsigned char)out[cut] & 0xC0) == 0x80)
            cut--;
        out.resize(cut);
        while (!out.empty() && (out.back() == '.' || out.back() == ' '))
            out.pop_back();
    }
    if (out.empty())
        return "";
    std::string stem = out.substr(0, out.find('.'));
    while (!stem.empty() && stem.back() == ' ')
        stem.pop_back();
    for (char& c : stem)
        c = (char)toupper((unsigned char)c);
    bool reserved = stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" || stem == "CONIN$" || stem == "CONOUT$"
        || ((stem.compare(0, 3, "COM") == 0 || stem.compare(0, 3, "LPT") == 0)
            && (stem.size() == 4 ? isdigit((unsigned char)stem[3]) != 0
                : stem == "COM\xc2\xb9" || stem == "COM\xc2\xb2" || stem == "COM\xc2\xb3" || stem == "LPT\xc2\xb9" || stem == "LPT\xc2\xb2"
                    || stem == "LPT\xc2\xb3"));
    if (reserved)
        out = "_" + out;
    char hash[16];
    snprintf(hash, sizeof(hash), " ~%08x", Fnv32(name));
    return out + hash;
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

void ApplyMetadata(const MetadataIndex& index, bool libretro, LibraryEntry& e)
{
    e.RaGameId = 0;
    e.RaGame = nullptr;
    e.ArtFile = {};
    e.TitleArtFile = {};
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
    else if (!index.HasHashLibrary)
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
            e.TitleArtFile = art->second[kArtTitle];
            raIcon = art->second[kArtIcon];
            if (!e.ArtFile.empty())
                e.ArtSource = kArtRetroAchievements;
        }
    }
    if (libretro)
    {
        auto name = index.LibretroNames.find(e.Id);
        if (name != index.LibretroNames.end())
        {
            e.LibretroName = name->second;
            auto art = index.LibretroArt.find(name->second);
            if (art != index.LibretroArt.end())
            {
                if (e.ArtFile.empty())
                {
                    e.ArtFile = !art->second[0].empty() ? art->second[0] : art->second[1];
                    if (!e.ArtFile.empty())
                        e.ArtSource = kArtLibretro;
                }
                if (e.TitleArtFile.empty())
                    e.TitleArtFile = art->second[1];
            }
        }
    }
    if (e.ArtFile.empty() && !raIcon.empty())
    {
        e.ArtFile = raIcon;
        e.ArtSource = kArtRetroAchievements;
    }
}

void MetadataSync::Open(Library& library, const Config& config, const std::string& apiKey, bool libretro)
{
    Lib = &library;
    Db = &library.Database();
    Cfg = config;
    Key = apiKey;
    LibretroOn = libretro;
    ForceHashLibrary = config.SyncNow;
    Net = std::make_unique<Http::Client>(config.UserAgent);
    MediaDir = (library.ProfileDir() / "media").make_preferred();
    // new files' stamps start past any file time on disk
    StampCounter = (uint64_t)fs::file_time_type::clock::now().time_since_epoch().count();
    DatFile = (library.ProfileDir() / "libretro" / "Nintendo - Nintendo DS.dat").make_preferred();

    // what's stored: the hash library, the games, the ROMs' hashes, and the art on disk
    {
        std::lock_guard guard(Data);
        Db->LoadHashLibrary(HashLib);
        HasHashLib = !HashLib.empty();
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
    LoadDat();
    std::string last = Db->GetState("last_sync");
    LastSync = last.empty() ? 0 : _atoi64(last.c_str());
    printf("metadata: %zu hashes in the hash library, %zu games, %zu RetroAchievements and %zu libretro images on disk, %zu ROM hashes, %s,"
        " %s, libretro thumbnails %s%s\n", HashLib.size(), Games.size(), RaFiles.size(), LibretroFiles.size(), Hashes.size(),
        DatGames.empty() ? "no DAT" : (std::to_string(DatGames.size()) + " games in the DAT").c_str(), Key.empty() ? "no Web API key" : "a Web API key",
        LibretroOn ? "on" : "off", Cfg.NoSync ? ", --no-sync: no requests this run" : "");
    fflush(stdout);
    Publish(true);
    Worker = std::thread([this] { Run(); });
}

void MetadataSync::Close()
{
    {
        std::lock_guard guard(Lock);
        if (!Worker.joinable() && !Tester.joinable())
            return;
        Stopping = true;
    }
    Abort = true;
    if (Net)
        Net->Cancel();
    if (TestClient)
        TestClient->Cancel();
    Wake.notify_all();
    if (Worker.joinable())
        Worker.join();
    if (Tester.joinable())
        Tester.join();
    printf("metadata: requests this run: %s\n", RequestCounts().c_str());
    fflush(stdout);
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

void MetadataSync::SetLibretro(bool on)
{
    {
        std::lock_guard guard(Lock);
        if (LibretroOn == on)
            return;
        LibretroOn = on;
        if (!on)
            LibretroStop = true;
    }
    Publish(true);
    if (on)
        Request();
}

void MetadataSync::Request()
{
    {
        std::lock_guard guard(Lock);
        // the app's KEEP: a sync that's running, or waiting out a back-off, stays as it is (it or the next scan sees the new games)
        if (Running || RetryPending)
        {
            printf("metadata: a sync is %s: kept as it is\n", Running ? "running" : "waiting to try again");
            fflush(stdout);
            return;
        }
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
    std::string dat = Db->GetState("libretro_dat");
    if (!dat.empty() && _atoi64(dat.c_str()) <= cutoff)
        Db->SetState("libretro_dat_due", "1");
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
        if (Stopping)
            return;
        if (ClearQueued)
        {
            ClearQueued = false;
            lock.unlock();
            std::error_code ec;
            uintmax_t removed = fs::remove_all(MediaDir, ec);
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
        LibretroStop = !LibretroOn;
        LastStop.clear();
        lock.unlock();
        Net->Resume();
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
        // (--no-sync made no requests: that's no sync to show as the last one)
        if (outcome == Outcome::Done && !Cfg.NoSync)
        {
            int64_t now = NowMs();
            Db->SetState("last_sync", std::to_string(now));
            std::lock_guard guard(Lock);
            LastSync = now;
        }
        printf("metadata: sync %s in %.1f s; requests so far: %s\n", outcome == Outcome::Done ? "done" : outcome == Outcome::RetryLater
            ? "stopped early (it tries again later)" : "stopped", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(),
            RequestCounts().c_str());
        fflush(stdout);
        lock.lock();
        Running = false;
        Activity.clear();
        if (outcome == Outcome::RetryLater && RetryAttempts + 1 < kMaxRunAttempts)
        {
            // the app's WorkManager back-off: 15 minutes (Config::BackoffMs), doubling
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
        else if (outcome == Outcome::Done)
            RetryAttempts = 0;
    }
}

MetadataSync::Outcome MetadataSync::RunOnce()
{
    HashRoms();
    if (Aborted())
        return Outcome::Aborted;
    Publish(true);
    if (Cfg.NoSync)
    {
        printf("metadata: --no-sync: no requests\n");
        fflush(stdout);
        return Outcome::Done;
    }
    bool force;
    {
        std::lock_guard guard(Lock);
        force = ForceHashLibrary;
        ForceHashLibrary = false;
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

// The libretro DAT (clrmamepro format) into DatGames: each game's name, region, serial and its ROM's CRC32
bool MetadataSync::LoadDat()
{
    std::ifstream in(DatFile, std::ios::binary);
    if (!in)
        return false;
    std::vector<DatGame> games;
    std::unordered_map<std::string, size_t> byCrc;
    std::unordered_map<std::string, std::vector<size_t>> bySerial;
    std::string line;
    bool inGame = false;
    DatGame game;
    std::string crc;
    auto quoted = [](const std::string& text, size_t at)
    {
        size_t a = text.find('"', at);
        size_t b = a == std::string::npos ? a : text.find('"', a + 1);
        return b == std::string::npos ? std::string() : text.substr(a + 1, b - a - 1);
    };
    while (std::getline(in, line))
    {
        std::string t = Trim(line);
        if (t.rfind("game (", 0) == 0 || t == "game(")
        {
            inGame = true;
            game = {};
            crc.clear();
        }
        else if (!inGame)
            continue;
        else if (t == ")")
        {
            if (!game.Name.empty())
            {
                size_t index = games.size();
                games.push_back(game);
                if (!crc.empty())
                    byCrc.emplace(Lower(crc), index);
                if (game.Serial.size() == 4)
                    bySerial[game.Serial].push_back(index);
            }
            inGame = false;
        }
        else if (t.rfind("name \"", 0) == 0)
            game.Name = quoted(t, 4);
        else if (t.rfind("region \"", 0) == 0)
            game.Region = quoted(t, 6);
        else if (t.rfind("serial \"", 0) == 0)
            game.Serial = quoted(t, 6);
        else if (t.rfind("rom (", 0) == 0 || t.rfind("rom(", 0) == 0)
        {
            size_t at = t.find(" crc ");
            if (at != std::string::npos && crc.empty())
                crc = t.substr(at + 5, 8);
            size_t serial = t.find(" serial \"");
            if (serial != std::string::npos && game.Serial.empty())
                game.Serial = quoted(t, serial + 7);
        }
    }
    if (games.size() < 100)
        return false;
    std::lock_guard guard(Data);
    DatGames = std::move(games);
    DatByCrc = std::move(byCrc);
    DatBySerial = std::move(bySerial);
    return true;
}

bool MetadataSync::DownloadDat()
{
    SetActivity("Downloading the libretro DAT");
    Count("dat");
    Http::Request req;
    req.Url = Cfg.DatUrl;
    req.MaxBytes = 64u << 20;
    req.TimeoutMs = 60000;
    req.TotalTimeoutMs = 600000;
    Http::Response r = Net->Get(req);
    std::string text = r.Ok() ? r.BodyText() : std::string();
    // the DAT at all: clrmamepro's header first
    bool ok = r.Ok() && Trim(text.substr(0, 64)).rfind("clrmamepro", 0) == 0;
    if (!ok)
    {
        printf("metadata: the libretro DAT didn't come (%s%s)\n", Http::Describe(r).c_str(), r.Ok() ? ", not a DAT" : "");
        fflush(stdout);
        return false;
    }
    fs::path keep = DatFile;
    keep += ".old";
    std::error_code ec;
    if (fs::exists(DatFile, ec))
        fs::rename(DatFile, keep, ec);
    if (!WriteFileAtomically(DatFile, text.data(), text.size(), ".part") || !LoadDat())
    {
        // a DAT this can't read: the old one back
        fs::remove(DatFile, ec);
        if (fs::exists(keep, ec))
            fs::rename(keep, DatFile, ec);
        LoadDat();
        printf("metadata: the libretro DAT that came can't be read; %s\n", DatGames.empty() ? "no DAT" : "the old one stays");
        fflush(stdout);
        return false;
    }
    fs::remove(keep, ec);
    Db->SetState("libretro_dat", std::to_string(NowMs()));
    Db->SetState("libretro_dat_due", "");
    printf("metadata: libretro DAT: %zu games (%zu bytes)\n", DatGames.size(), text.size());
    fflush(stdout);
    return true;
}

// No-Intro name for [e]: CRC32 entry, else serial; region first, retail over demo or beta.
std::string MetadataSync::LibretroNameFor(const LibraryEntry& e) const
{
    auto h = Hashes.find(e.Id);
    if (h != Hashes.end() && h->second.FileSize == e.FileSize && h->second.FileTime == e.FileTime)
    {
        auto crc = DatByCrc.find(h->second.Crc32);
        if (crc != DatByCrc.end())
            return DatGames[crc->second].Name;
    }
    auto serial = DatBySerial.find(e.GameCode);
    if (serial == DatBySerial.end())
        return "";
    std::string region = RegionWord(e.GameCode);
    int best = -1, bestScore = -1;
    for (size_t index : serial->second)
    {
        const DatGame& g = DatGames[index];
        int score = (IsOddRelease(g.Name) ? 0 : 2) + (!region.empty() && (g.Region.find(region) != std::string::npos
            || g.Name.find(region) != std::string::npos) ? 1 : 0);
        if (score > bestScore)
        {
            best = (int)index;
            bestScore = score;
        }
    }
    return best >= 0 ? DatGames[best].Name : "";
}

MetadataSync::Outcome MetadataSync::LibretroPhase()
{
    {
        std::lock_guard guard(Lock);
        if (!LibretroOn)
            return Outcome::Done;
    }
    // the games RetroAchievements has no box art or title screen for (by their row), which libretro may have
    std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
    auto needs = [&](const LibraryEntry& e, bool& box, bool& title)
    {
        box = title = true;
        auto id = e.RaHash.empty() ? HashLib.end() : HashLib.find(Lower(e.RaHash));
        if (id == HashLib.end())
            return;
        auto row = Games.find(id->second);
        if (row == Games.end())
            return;
        box = row->second.ImageBoxArt.empty() && row->second.ImageTitle.empty();
        title = row->second.ImageTitle.empty();
    };
    bool any = false;
    {
        std::lock_guard guard(Data);
        for (const LibraryEntry& e : *entries)
        {
            bool box, title;
            needs(e, box, title);
            any = any || (e.State == LibraryEntry::kRead && (box || title));
        }
    }
    if (!any)
        return Outcome::Done;
    bool haveDat;
    {
        std::lock_guard guard(Data);
        haveDat = !DatGames.empty();
    }
    bool due = Db->GetState("libretro_dat_due") == "1";
    if (!haveDat || due)
        DownloadDat();
    if (LibretroAborted())
        return Outcome::Aborted;
    std::map<std::string, int64_t> missing;
    Db->LoadLibretroMissing(missing);

    // what to download: (name, kind) for each game's name, once
    struct Job { std::string Name; int Kind; };
    std::vector<Job> jobs;
    {
        std::lock_guard guard(Data);
        if (DatGames.empty())
            return Outcome::Done;
        std::set<std::pair<std::string, int>> queued;
        for (const LibraryEntry& e : *entries)
        {
            if (e.State != LibraryEntry::kRead)
                continue;
            bool box, title;
            needs(e, box, title);
            std::string name = LibretroNameFor(e);
            if (name.empty())
                continue;
            for (int kind = 0; kind < 2; kind++)
            {
                if (!(kind == 0 ? box : title) || missing.count(name + "|" + kLibretroKinds[kind])
                    || LibretroFolderName(name).empty() || LibretroFiles.count({LibretroFolderName(name), kind}) || !queued.insert({name, kind}).second)
                    continue;
                jobs.push_back({name, kind});
            }
        }
    }
    Publish(true);
    if (jobs.empty())
        return Outcome::Done;
    std::shuffle(jobs.begin(), jobs.end(), std::mt19937(std::random_device()()));
    printf("metadata: libretro: %zu images to ask for\n", jobs.size());
    fflush(stdout);
    SetActivity("Downloading libretro art (" + std::to_string(jobs.size()) + (jobs.size() == 1 ? " image)" : " images)"));

    // Like the app, but a libretro 404 does not count toward stopping; ten in a row without a save stops.
    std::mutex m;
    int failures = 0, missingInARow = 0;
    bool savedAny = false, stopped = false, retry = false;
    std::vector<std::pair<std::string, int>> held;
    int64_t now = NowMs();
    TwoAtATime(jobs, [&](const Job& job)
    {
        {
            std::lock_guard g(m);
            if (stopped || LibretroAborted())
                return;
        }
        std::string file = LibretroFileName(job.Name), folder = LibretroFolderName(job.Name);
        // (on disk only under media\libretro, whatever the DAT's name is)
        fs::path dir = (MediaDir / "libretro" / PathFromUtf8(folder)).lexically_normal();
        if (folder.empty() || dir.parent_path() != (MediaDir / "libretro").lexically_normal())
        {
            fprintf(stderr, "metadata: no folder for the libretro name \"%s\"; skipped\n", job.Name.c_str());
            return;
        }
        Http::Request req;
        req.Url = Cfg.ThumbnailsBase + "/" + kLibretroFolders[job.Kind] + "/" + Http::UrlEncode(file) + ".png";
        int clearCount = ClearCount;
        Count("libretro");
        Http::Response r = Net->Get(req);
        int status = r.Err == Http::Response::Error::Cancelled ? -100 : r.Err == Http::Response::Error::TooLarge ? -101
            : r.Err != Http::Response::Error::None ? -102 : r.Status != 200 ? r.Status
            : Lower(r.ContentType).rfind("text", 0) == 0 ? -102 : 200;
        SaveResult saved = status == 200 ? SaveArt(dir / (std::string(kLibretroKinds[job.Kind]) + ".png"), r.Body, clearCount)
            : SaveResult::Failed;
        ArtOutcome outcome = DecideArtOutcome(status, saved == SaveResult::Saved, saved == SaveResult::NotAnImage);
        std::lock_guard g(m);
        if (saved == SaveResult::Saved)
        {
            {
                std::lock_guard guard(Data);
                LibretroFiles[{folder, job.Kind}] = NewStamp();
            }
            savedAny = true;
            failures = missingInARow = 0;
            for (const auto& [name, kind] : held)
                Db->StoreLibretroMissing(name, kLibretroKinds[kind], now);
            held.clear();
        }
        else if (status == 404 || status == 410)
        {
            missingInARow++;
            if (savedAny)
                Db->StoreLibretroMissing(job.Name, kLibretroKinds[job.Kind], now);
            else
                held.emplace_back(job.Name, job.Kind);
            if (!savedAny && missingInARow >= kMaxLibretroMissingInARow)
                stopped = true;
        }
        else if (outcome == ArtOutcome::RateLimited)
            stopped = retry = true;
        else if (outcome == ArtOutcome::HostProblem || outcome == ArtOutcome::NotAnImage || outcome == ArtOutcome::ImageUnavailable)
        {
            failures++;
            if (failures >= kMaxConsecutiveArtFailures)
                stopped = retry = true;
        }
        printf("metadata: libretro %s of \"%s\": %s\n", kLibretroKinds[job.Kind], job.Name.c_str(), saved == SaveResult::Saved ? "saved"
            : status == 404 || status == 410 ? "none there" : (status > 0 ? "HTTP " + std::to_string(status) : std::string("failed")).c_str());
        fflush(stdout);
        if (saved == SaveResult::Saved)
            Publish(false);
    });
    if (stopped)
    {
        printf("metadata: libretro art stopped for this run (%s)\n", retry ? "failures in a row, or asked to slow down" : "nothing found");
        fflush(stdout);
        std::lock_guard guard(Lock);
        LastStop = "libretro art downloads failed";
    }
    if (!held.empty())
    {
        printf("metadata: %zu libretro images not found, not remembered (no image came this run)\n", held.size());
        fflush(stdout);
    }
    return retry && savedAny ? Outcome::RetryLater : Outcome::Done;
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
    bool libretro;
    {
        std::lock_guard guard(Lock);
        libretro = LibretroOn;
    }
    {
        std::lock_guard guard(Data);
        index->HasHashLibrary = HasHashLib;
        index->Hashes.insert(Hashes.begin(), Hashes.end());
        for (const LibraryEntry& e : *entries)
        {
            if (e.State != LibraryEntry::kRead)
                continue;
            if (!e.RaHash.empty())
            {
                auto id = HashLib.find(Lower(e.RaHash));
                if (id != HashLib.end())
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
            if (!DatGames.empty())
            {
                std::string name = LibretroNameFor(e);
                if (!name.empty())
                {
                    index->LibretroNames[e.Id] = name;
                    std::string folder = LibretroFolderName(name);
                    std::array<ArtRef, 2> files;
                    for (int kind = 0; kind < 2 && !folder.empty(); kind++)
                    {
                        auto file = LibretroFiles.find({folder, kind});
                        if (file != LibretroFiles.end())
                            files[kind] = {PathToUtf8(MediaDir / "libretro" / PathFromUtf8(folder) / (std::string(kLibretroKinds[kind]) + ".png")),
                                file->second};
                    }
                    index->LibretroArt[name] = files;
                }
            }
        }
    }
    Lib->SetMetadata(index, libretro);
}

}
