#include "MetadataSync.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <utility>

#include "FileUtil.h"
#include "Library.h"
#include "LibraryDb.h"
#include "MetadataArtRules.h"
#include "MetadataSyncInternal.h"
#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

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

std::string MetadataSync::LibretroArtKey(RomSystem system, const std::string& name)
{
    // (no No-Intro name has a |)
    return system == RomSystem::Gba && !name.empty() ? "gba|" + name : name;
}

std::string MetadataSync::LibretroFolderName(const std::string& key)
{
    // Makes a Windows-safe folder name: strips bad characters and reserved names, appends the key's hash.
    std::string out = LibretroFileName(key);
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
    snprintf(hash, sizeof(hash), " ~%08x", Fnv32(key));
    return out + hash;
}

// [lists]' libretro DAT (clrmamepro format) into its DatGames: each game's name, region, serial and its ROM's CRC32
bool MetadataSync::LoadDat(SystemLists& lists)
{
    std::ifstream in(lists.DatFile, std::ios::binary);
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
    lists.DatGames = std::move(games);
    lists.DatByCrc = std::move(byCrc);
    lists.DatBySerial = std::move(bySerial);
    return true;
}

bool MetadataSync::DownloadDat(SystemLists& lists)
{
    SetActivity("Downloading the libretro DAT");
    Count("dat");
    Http::Request req;
    req.Url = lists.DatUrl;
    req.MaxBytes = 64u << 20;
    req.TimeoutMs = 60000;
    req.TotalTimeoutMs = 600000;
    Http::Response r = Net->Get(req);
    std::string text = r.Ok() ? r.BodyText() : std::string();
    // the DAT at all: clrmamepro's header first
    bool ok = r.Ok() && Trim(text.substr(0, 64)).rfind("clrmamepro", 0) == 0;
    std::string file = PathToUtf8(lists.DatFile.filename());
    if (!ok)
    {
        printf("metadata: the libretro DAT \"%s\" didn't come (%s%s)\n", file.c_str(), Http::Describe(r).c_str(), r.Ok() ? ", not a DAT" : "");
        fflush(stdout);
        return false;
    }
    fs::path keep = lists.DatFile;
    keep += ".old";
    std::error_code ec;
    if (fs::exists(lists.DatFile, ec))
        fs::rename(lists.DatFile, keep, ec);
    if (!WriteFileAtomically(lists.DatFile, text.data(), text.size(), ".part") || !LoadDat(lists))
    {
        // a DAT this can't read: the old one back
        fs::remove(lists.DatFile, ec);
        if (fs::exists(keep, ec))
            fs::rename(keep, lists.DatFile, ec);
        LoadDat(lists);
        printf("metadata: the libretro DAT \"%s\" that came can't be read; %s\n", file.c_str(), lists.DatGames.empty() ? "no DAT" : "the old one stays");
        fflush(stdout);
        return false;
    }
    fs::remove(keep, ec);
    Db->SetState(lists.DatState, std::to_string(NowMs()));
    Db->SetState(lists.DatState + "_due", "");
    printf("metadata: libretro DAT \"%s\": %zu games (%zu bytes)\n", file.c_str(), lists.DatGames.size(), text.size());
    fflush(stdout);
    return true;
}

// No-Intro name for [e] in its system's DAT: CRC32 entry, else serial; region first, retail over demo or beta.
std::string MetadataSync::LibretroNameFor(const LibraryEntry& e) const
{
    const SystemLists& lists = ListsOf(e.System);
    auto h = Hashes.find(e.Id);
    if (h != Hashes.end() && h->second.FileSize == e.FileSize && h->second.FileTime == e.FileTime)
    {
        auto crc = lists.DatByCrc.find(h->second.Crc32);
        if (crc != lists.DatByCrc.end())
            return lists.DatGames[crc->second].Name;
    }
    auto serial = lists.DatBySerial.find(e.GameCode);
    if (serial == lists.DatBySerial.end())
        return "";
    std::string region = RegionWord(e.GameCode);
    int best = -1, bestScore = -1;
    for (size_t index : serial->second)
    {
        const DatGame& g = lists.DatGames[index];
        int score = (IsOddRelease(g.Name) ? 0 : 2) + (!region.empty() && (g.Region.find(region) != std::string::npos
            || g.Name.find(region) != std::string::npos) ? 1 : 0);
        if (score > bestScore)
        {
            best = (int)index;
            bestScore = score;
        }
    }
    return best >= 0 ? lists.DatGames[best].Name : "";
}

MetadataSync::Outcome MetadataSync::LibretroPhase()
{
    {
        std::lock_guard guard(Lock);
        if (!LibretroOn)
            return Outcome::Done;
    }
    bool retry = false, slowDown = false;
    for (SystemLists& lists : Lists)
    {
        // (both systems' art comes from one host)
        if (slowDown || LibretroAborted())
            break;
        retry |= DownloadLibretroArt(lists, slowDown) == Outcome::RetryLater;
    }
    return retry ? Outcome::RetryLater : Outcome::Done;
}

MetadataSync::Outcome MetadataSync::DownloadLibretroArt(SystemLists& lists, bool& slowDown)
{
    // the games RetroAchievements has no box art or title screen for (by their row), which libretro may have
    std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
    auto needs = [&](const LibraryEntry& e, bool& box, bool& title)
    {
        box = title = e.State == LibraryEntry::kRead && &ListsOf(e.System) == &lists;
        auto id = e.RaHash.empty() ? lists.HashLib.end() : lists.HashLib.find(Lower(e.RaHash));
        if (!box || id == lists.HashLib.end())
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
            any = any || box || title;
        }
    }
    if (!any)
        return Outcome::Done;
    bool haveDat;
    {
        std::lock_guard guard(Data);
        haveDat = !lists.DatGames.empty();
    }
    bool due = Db->GetState(lists.DatState + "_due") == "1";
    if (!haveDat || due)
        DownloadDat(lists);
    if (LibretroAborted())
        return Outcome::Aborted;
    {
        std::lock_guard guard(Data);
        haveDat = !lists.DatGames.empty();
    }
    if (!haveDat)
    {
        std::lock_guard guard(Lock);
        LastStop = "libretro's game list didn't come";
        return Outcome::RetryLater;
    }
    std::map<std::string, int64_t> missing;
    Db->LoadLibretroMissing(missing);

    // what to download: (name, kind) for each game's name, once
    struct Job { std::string Name, Key, Folder; int Kind; };
    std::vector<Job> jobs;
    {
        std::lock_guard guard(Data);
        std::set<std::pair<std::string, int>> queued;
        for (const LibraryEntry& e : *entries)
        {
            bool box, title;
            needs(e, box, title);
            std::string name = box || title ? LibretroNameFor(e) : std::string();
            if (name.empty())
                continue;
            std::string key = LibretroArtKey(e.System, name), folder = LibretroFolderName(key);
            for (int kind = 0; kind < 2; kind++)
            {
                if (!(kind == 0 ? box : title) || missing.count(key + "|" + kLibretroKinds[kind])
                    || folder.empty() || LibretroFiles.count({folder, kind}) || !queued.insert({key, kind}).second)
                    continue;
                jobs.push_back({name, key, folder, kind});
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
        // (on disk only under media\libretro, whatever the DAT's name is)
        fs::path dir = NormalPath(MediaDir / "libretro" / PathFromUtf8(job.Folder));
        if (dir.parent_path() != NormalPath(MediaDir / "libretro"))
        {
            fprintf(stderr, "metadata: no folder for the libretro name \"%s\"; skipped\n", job.Name.c_str());
            return;
        }
        Http::Request req;
        req.Url = lists.ThumbnailsBase + "/" + kLibretroFolders[job.Kind] + "/" + Http::UrlEncode(LibretroFileName(job.Name)) + ".png";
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
                LibretroFiles[{job.Folder, job.Kind}] = NewStamp();
            }
            savedAny = true;
            failures = missingInARow = 0;
            for (const auto& [key, kind] : held)
                Db->StoreLibretroMissing(key, kLibretroKinds[kind], now);
            held.clear();
        }
        else if (status == 404 || status == 410)
        {
            missingInARow++;
            if (savedAny)
                Db->StoreLibretroMissing(job.Key, kLibretroKinds[job.Kind], now);
            else
                held.emplace_back(job.Key, job.Kind);
            if (!savedAny && missingInARow >= kMaxLibretroMissingInARow)
                stopped = true;
        }
        else if (outcome == ArtOutcome::RateLimited)
            stopped = retry = slowDown = true;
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

}
