#include "MetadataSync.h"

#include <algorithm>
#include <cstdio>
#include <random>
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

namespace
{

// "/Images/012345.png" -> "012345.png"; empty for anything but a plain image name, so it can't point elsewhere (the app's IMAGE_PATH)
std::string ImageName(const std::string& path)
{
    const std::string prefix = "/Images/";
    if (path.compare(0, prefix.size(), prefix) != 0)
        return "";
    std::string name = path.substr(prefix.size());
    size_t dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0)
        return "";
    for (size_t i = 0; i < dot; i++)
    {
        char c = name[i];
        if (!isalnum((unsigned char)c) && c != '_' && c != '-')
            return "";
    }
    std::string ext = Lower(name.substr(dot + 1));
    if (ext != "png" && ext != "jpg" && ext != "jpeg" && ext != "gif" && ext != "webp")
        return "";
    return name;
}

// what RetroAchievements returns for a game with no icon or no other image
bool IsPlaceholder(const std::string& path)
{
    return path == "/Images/000001.png" || path == "/Images/000002.png";
}

std::string JsonText(const picojson::object& o, const char* key, bool& malformed)
{
    auto it = o.find(key);
    if (it == o.end() || it->second.is<picojson::null>())
        return "";
    if (it->second.is<std::string>())
        return Trim(it->second.get<std::string>());
    // (a number is taken as text, as the app's lenient parser does; anything else doesn't fit the field)
    if (it->second.is<double>() || it->second.is<bool>())
        return Trim(it->second.to_str());
    malformed = true;
    return "";
}

}

void MetadataSync::LoadHashLibrary(RomSystem system)
{
    std::map<std::string, int64_t>& hashes = ListsOf(system).HashLib;
    hashes.clear();
    for (const HashConsole& console : kHashConsoles)
    {
        if (console.System == system)
            Db->LoadHashLibrary(console.Id, hashes);
    }
}

// RetroAchievements' hash library for the consoles whose games are there: replaced when over a day old (or [force]), kept when the call fails
bool MetadataSync::UpdateHashLibrary(bool force)
{
    std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
    std::array<bool, 2> hasGames {};
    for (const LibraryEntry& e : *entries)
        hasGames[(size_t)e.System] |= e.State == LibraryEntry::kRead && !e.RaHash.empty();
    {
        // (the DS lists are fetched with both sources of covers off too)
        std::lock_guard guard(Lock);
        hasGames[(size_t)RomSystem::Gba] &= !Key.empty() || LibretroOn;
    }
    if (!hasGames[0] && !hasGames[1])
        return false;
    int64_t now = NowMs();
    for (const auto& [console, system] : kHashConsoles)
    {
        if (!hasGames[(size_t)system])
            continue;
        std::string key = "hash_library_" + std::to_string(console);
        std::string last = Db->GetState(key);
        if (!force && !last.empty() && now - _atoi64(last.c_str()) < kDayMs)
            continue;
        if (Aborted())
            return true;
        SetActivity("Updating RetroAchievements' hash library");
        Count("hashlibrary");
        Http::Request req;
        req.Url = Cfg.RaBase + "/dorequest.php?r=hashlibrary&c=" + std::to_string(console);
        req.FollowRedirects = false;
        req.MaxBytes = 32u << 20;
        req.TimeoutMs = 30000;
        Http::Response r = Net->Get(req);
        if (r.Err == Http::Response::Error::Cancelled)
            return true;
        std::vector<std::pair<std::string, int64_t>> hashes;
        bool ok = r.Ok();
        if (ok)
        {
            picojson::value v;
            std::string error = ParseJson(r.BodyText(), v);
            ok = error.empty() && v.is<picojson::object>() && v.contains("Success") && v.get("Success").is<bool>() && v.get("Success").get<bool>()
                && v.contains("MD5List") && v.get("MD5List").is<picojson::object>();
            if (ok)
            {
                for (const auto& [hash, id] : v.get("MD5List").get<picojson::object>())
                {
                    if (id.is<double>() && hash.size() == 32 && id.get<double>() > 0)
                        hashes.emplace_back(Lower(hash), (int64_t)id.get<double>());
                }
            }
        }
        if (!ok)
        {
            printf("metadata: the hash library for console %d didn't come (%s%s); the stored one stays\n", console, Http::Describe(r).c_str(),
                r.Ok() ? ", not the answer expected" : "");
            fflush(stdout);
            continue;
        }
        if (Db->StoreHashLibrary(console, hashes))
            Db->SetState(key, std::to_string(now));
        printf("metadata: hash library for console %d: %zu hashes\n", console, hashes.size());
        fflush(stdout);
        std::lock_guard guard(Data);
        LoadHashLibrary(system);
    }
    return true;
}

MetadataSync::GameResult MetadataSync::GetGame(int64_t gameId, const std::string& key, Http::Client& client)
{
    GameResult result;
    Http::Request req;
    req.Url = Cfg.RaBase + "/API/API_GetGame.php?i=" + std::to_string(gameId) + "&y=" + Http::UrlEncode(key);
    // a redirect could take the key to another host
    req.FollowRedirects = false;
    req.MaxBytes = 1u << 20;
    Count("API_GetGame");
    Http::Response r = client.Get(req);
    if (r.Err == Http::Response::Error::Cancelled)
    {
        result.Type = GameResult::Cancelled;
        return result;
    }
    if (r.Err != Http::Response::Error::None)
    {
        result.Type = GameResult::Network;
        return result;
    }
    result.Code = r.Status;
    if (r.Status == 401 || r.Status == 403)
    {
        result.Type = GameResult::InvalidKey;
        return result;
    }
    if (r.Status == 429)
    {
        result.Type = GameResult::RateLimited;
        return result;
    }
    if (r.Status != 200)
    {
        result.Type = GameResult::HttpError;
        return result;
    }
    picojson::value v;
    if (!ParseJson(r.BodyText(), v).empty())
    {
        result.Type = GameResult::Unexpected;
        return result;
    }
    // only an empty answer means an unknown game; an object about something else (an error message) isn't an answer about it at all
    if ((v.is<picojson::array>() && v.get<picojson::array>().empty()) || (v.is<picojson::object>() && v.get<picojson::object>().empty()))
    {
        result.Type = GameResult::NotFound;
        return result;
    }
    if (!v.is<picojson::object>() || !v.contains("Title"))
    {
        result.Type = GameResult::Unexpected;
        return result;
    }
    const picojson::object& o = v.get<picojson::object>();
    bool malformed = false;
    RaGameRow& row = result.Row;
    row.GameId = gameId;
    row.Title = JsonText(o, "Title", malformed);
    row.Publisher = JsonText(o, "Publisher", malformed);
    row.Developer = JsonText(o, "Developer", malformed);
    row.Genre = JsonText(o, "Genre", malformed);
    row.Released = JsonText(o, "Released", malformed);
    row.ReleasedGranularity = JsonText(o, "ReleasedAtGranularity", malformed);
    auto image = [&](const char* field)
    {
        std::string path = JsonText(o, field, malformed);
        return IsPlaceholder(path) ? std::string() : path;
    };
    row.ImageIcon = image("ImageIcon");
    row.ImageTitle = image("ImageTitle");
    row.ImageIngame = image("ImageIngame");
    row.ImageBoxArt = image("ImageBoxArt");
    if (malformed)
    {
        result.Type = GameResult::Malformed;
        return result;
    }
    result.Type = row.Title.empty() ? GameResult::NotFound : GameResult::Ok;
    return result;
}

void MetadataSync::StoreGame(const RaGameRow& row)
{
    Db->StoreGame(row);
    {
        std::lock_guard guard(Data);
        Games[row.GameId] = row;
    }
    Publish(false);
}

void MetadataSync::DeleteRaArt(int64_t gameId)
{
    std::error_code ec;
    RemoveTree(MediaDir / "ra" / std::to_string(gameId), ec);
    std::lock_guard guard(Data);
    for (int kind = 0; kind < kArtKinds; kind++)
        RaFiles.erase({gameId, kind});
}

MetadataSync::Outcome MetadataSync::RetroAchievementsPhase()
{
    std::string key;
    {
        std::lock_guard guard(Lock);
        key = Key;
    }
    if (key.empty())
        return Outcome::Done;
    // the distinct games the library's ROMs are
    std::vector<int64_t> gameIds;
    {
        std::shared_ptr<const std::vector<LibraryEntry>> entries = Lib->Entries();
        std::lock_guard guard(Data);
        std::set<int64_t> ids;
        for (const LibraryEntry& e : *entries)
        {
            const std::map<std::string, int64_t>& hashes = ListsOf(e.System).HashLib;
            auto id = e.State != LibraryEntry::kRead || e.RaHash.empty() ? hashes.end() : hashes.find(Lower(e.RaHash));
            if (id != hashes.end() && ids.insert(id->second).second)
                gameIds.push_back(id->second);
        }
    }
    if (gameIds.empty())
        return Outcome::Done;
    ArtTracker art;
    NotFoundHoldBack notFounds;

    // first the art an earlier run left missing, which needs no API calls
    DownloadMissingRaArt(gameIds, art);
    if (RaAborted())
        return Outcome::Aborted;

    // read after that, since that can clear image paths, which storing these rows again later would otherwise bring back
    std::map<int64_t, RaGameRow> rows;
    {
        std::lock_guard guard(Data);
        rows = Games;
    }
    // games with no row yet, then those whose last fetch failed, longest ago first; "not found" waits for a manual refresh
    std::vector<int64_t> toFetch;
    for (int64_t id : gameIds)
    {
        auto row = rows.find(id);
        if (row == rows.end() || row->second.FetchStatus == RaGameRow::kFailed)
            toFetch.push_back(id);
    }
    std::sort(toFetch.begin(), toFetch.end(), [&](int64_t a, int64_t b)
    {
        auto ra = rows.find(a), rb = rows.find(b);
        int64_t ta = ra == rows.end() ? -1 : ra->second.FetchedAt, tb = rb == rows.end() ? -1 : rb->second.FetchedAt;
        return ta != tb ? ta < tb : a < b;
    });
    printf("metadata: RetroAchievements: %zu games, %zu to fetch\n", gameIds.size(), toFetch.size());
    fflush(stdout);
    for (size_t at = 0; at < toFetch.size(); at += kGamesPerBatch)
    {
        std::vector<int64_t> batch(toFetch.begin() + at, toFetch.begin() + std::min(toFetch.size(), at + kGamesPerBatch));
        int stop = FetchBatch(batch, rows, notFounds);
        if (stop == 3 || RaAborted())
            return Outcome::Aborted;
        // even after a stop: being told to slow down by the API says nothing about the media host, and these rows are stored
        std::set<int64_t> held = notFounds.HeldIds();
        std::vector<int64_t> artFor;
        for (int64_t id : batch)
        {
            if (!held.count(id))
                artFor.push_back(id);
        }
        DownloadMissingRaArt(artFor, art);
        if (RaAborted())
            return Outcome::Aborted;
        if (stop == 1)
            return Outcome::Done;
        if (stop == 2)
            return Outcome::RetryLater;
    }
    // every game got its turn, so what's still held was never contradicted, and this few can really be missing
    for (const RaGameRow& row : notFounds.Release())
        StoreGame(row);
    if (art.ShouldRetry())
    {
        std::lock_guard guard(Lock);
        LastStop = "Too many art downloads failed in a row";
        return Outcome::RetryLater;
    }
    return Outcome::Done;
}

// API_GetGame for [batch]: 0 done, 1 stop for good, 2 retry later, 3 stopped.
int MetadataSync::FetchBatch(const std::vector<int64_t>& batch, std::map<int64_t, RaGameRow>& rows, NotFoundHoldBack& notFounds)
{
    std::string key;
    {
        std::lock_guard guard(Lock);
        key = Key;
    }
    for (int64_t gameId : batch)
    {
        if (RaAborted())
            return 3;
        {
            std::lock_guard guard(Lock);
            Activity = "Fetching game details (game " + std::to_string(gameId) + ")";
        }
        auto prevIt = rows.find(gameId);
        const RaGameRow* previous = prevIt == rows.end() ? nullptr : &prevIt->second;
        GameResult result = GetGame(gameId, key, *Net);
        // the key was removed meanwhile: its answer isn't stored
        if (RaStop)
        {
            printf("metadata: the Web API key was removed: no more RetroAchievements calls this run\n");
            fflush(stdout);
            return 3;
        }
        int64_t now = NowMs();
        auto stopLater = [&](const char* why, bool markFailed)
        {
            if (markFailed)
            {
                // being marked puts it behind the others next time, so one game the server chokes on can't hold up the rest every run
                RaGameRow failed = WithStatus(previous, gameId, RaGameRow::kFailed, now);
                StoreGame(failed);
                rows[gameId] = failed;
            }
            printf("metadata: game %lld: %s; the API waits for a later sync\n", (long long)gameId, why);
            fflush(stdout);
            std::lock_guard guard(Lock);
            LastStop = why;
            return 2;
        };
        switch (result.Type)
        {
        case GameResult::Cancelled:
            return 3;
        case GameResult::Ok:
        {
            RaGameRow row = result.Row;
            row.FetchedAt = now;
            row.FetchStatus = RaGameRow::kOk;
            // a real answer shows the API is working, so the "not found" before it were real too
            for (const RaGameRow& held : notFounds.Release())
                StoreGame(held);
            if (IsArtOutdated(previous, row))
                DeleteRaArt(gameId);
            StoreGame(row);
            rows[gameId] = row;
            printf("metadata: game %lld: \"%s\"%s%s%s\n", (long long)gameId, row.Title.c_str(), row.ImageBoxArt.empty() ? "" : ", box art",
                row.ImageTitle.empty() ? "" : ", title screen", row.ImageIcon.empty() ? "" : ", icon");
            break;
        }
        case GameResult::NotFound:
        {
            RaGameRow row = WithStatus(previous, gameId, RaGameRow::kNotFound, now);
            printf("metadata: game %lld: not found\n", (long long)gameId);
            if (notFounds.Hold(row))
            {
                // they could really be missing, which only an answer about a game that exists can tell
                if (!Sleep(Cfg.ApiDelayMs))
                    return 3;
                GameResult control = GetGame(kControlGameId, key, *Net);
                if (control.Type == GameResult::Cancelled)
                    return 3;
                if (control.Type == GameResult::Ok)
                {
                    printf("metadata: the control call for game 1 answered: the games not found stand\n");
                    for (const RaGameRow& held : notFounds.Release())
                        StoreGame(held);
                }
                else
                {
                    for (const RaGameRow& held : notFounds.ReleaseAsFailed())
                    {
                        StoreGame(held);
                        rows[held.GameId] = held;
                    }
                    return stopLater("three games not found in a row, and the control call for game 1 didn't answer either", false);
                }
            }
            break;
        }
        case GameResult::InvalidKey:
        {
            printf("metadata: RetroAchievements rejected the Web API key (HTTP %d): no more API calls this run\n", result.Code);
            fflush(stdout);
            std::lock_guard guard(Lock);
            LastStop = "RetroAchievements rejected the Web API key";
            return 1;
        }
        case GameResult::RateLimited:
            return stopLater("RetroAchievements asked to slow down (HTTP 429)", false);
        case GameResult::Network:
            return stopLater("no answer from RetroAchievements", true);
        case GameResult::Unexpected:
            return stopLater("an answer that isn't game data", true);
        case GameResult::HttpError:
        {
            // Only a 4xx is about this request; other codes such as 503 would hit every game.
            if (result.Code >= 400 && result.Code <= 499 && result.Code != 404)
            {
                RaGameRow failed = WithStatus(previous, gameId, RaGameRow::kFailed, now);
                StoreGame(failed);
                rows[gameId] = failed;
                printf("metadata: game %lld: HTTP %d, marked failed\n", (long long)gameId, result.Code);
                break;
            }
            char why[64];
            snprintf(why, sizeof(why), "RetroAchievements answered HTTP %d", result.Code);
            return stopLater(why, true);
        }
        case GameResult::Malformed:
        {
            RaGameRow failed = WithStatus(previous, gameId, RaGameRow::kFailed, now);
            StoreGame(failed);
            rows[gameId] = failed;
            printf("metadata: game %lld: a malformed answer, marked failed\n", (long long)gameId);
            break;
        }
        }
        fflush(stdout);
        if (!Sleep(Cfg.ApiDelayMs))
            return 3;
    }
    return 0;
}

int MetadataSync::DownloadRaImage(const std::string& imagePath, std::vector<uint8_t>& bytes)
{
    std::string name = ImageName(imagePath);
    if (name.empty())
        return -101;
    Http::Request req;
    req.Url = Cfg.MediaBase + "/Images/" + Http::UrlEncode(name);
    req.FollowRedirects = false;
    Count("image");
    Http::Response r = Net->Get(req);
    if (r.Err == Http::Response::Error::Cancelled)
        return -100;
    if (r.Err == Http::Response::Error::TooLarge || r.Err == Http::Response::Error::BadUrl)
        return -101;
    if (r.Err != Http::Response::Error::None)
        return -102;
    if (r.Status != 200)
        return r.Status;
    // a page instead of an image says something about the host, as a block or a challenge page would, and nothing about the image
    if (Lower(r.ContentType).rfind("text", 0) == 0)
        return -102;
    bytes = std::move(r.Body);
    return 200;
}

MetadataSync::SaveResult MetadataSync::SaveArt(const fs::path& file, const std::vector<uint8_t>& bytes, int clearCount)
{
    // (a WebP this Windows can't decode says nothing about the image: not a failure, and its path stays for a Windows that can)
    ImageCheck check = CheckImage(bytes.data(), bytes.size());
    if (check == ImageCheck::Unsupported)
    {
        printf("metadata: %s is WebP, which this Windows can't decode; skipped, not counted as a failure\n", PathToUtf8(file.filename()).c_str());
        fflush(stdout);
        return SaveResult::Unsupported;
    }
    if (check != ImageCheck::Ok)
        return SaveResult::NotAnImage;
    std::lock_guard guard(SaveLock);
    // cleared while it downloaded: the art is meant to be gone
    if (ClearCount != clearCount)
        return SaveResult::Discarded;
    return WriteFileAtomically(file, bytes.data(), bytes.size(), ".part") ? SaveResult::Saved : SaveResult::Failed;
}

void MetadataSync::DownloadMissingRaArt(const std::vector<int64_t>& gameIds, ArtTracker& tracker)
{
    if (tracker.Stopped || RaAborted() || gameIds.empty())
        return;
    std::set<int64_t> missingArt, missingTitle;
    std::map<int64_t, RaGameRow> rows;
    {
        std::lock_guard guard(Data);
        for (int64_t id : gameIds)
        {
            auto row = Games.find(id);
            if (row == Games.end())
                continue;
            int kind = ChooseArt(row->second);
            if (kind >= 0 && !RaFiles.count({id, kind}))
                missingArt.insert(id);
            if (!row->second.ImageTitle.empty() && !RaFiles.count({id, kArtTitle}))
                missingTitle.insert(id);
            if (missingArt.count(id) || missingTitle.count(id))
                rows[id] = row->second;
        }
    }
    std::vector<int64_t> jobs;
    for (const auto& [id, row] : rows)
        jobs.push_back(id);
    if (jobs.empty())
        return;
    // shuffled, so images that always fail (all that stays on the list from one run to the next) don't line up and stop every run
    std::shuffle(jobs.begin(), jobs.end(), std::mt19937(std::random_device()()));
    SetActivity("Downloading art for " + std::to_string(jobs.size()) + (jobs.size() == 1 ? " game" : " games"));
    TwoAtATime(jobs, [&](int64_t id)
    {
        if (RaAborted())
            return;
        // one at a time for a game, since each works from the row the last one left
        RaGameRow row = rows.at(id);
        if (missingArt.count(id) && !tracker.Stopped)
            row = DownloadRaArt(row, tracker);
        if (missingTitle.count(id) && !tracker.Stopped && !RaAborted())
            DownloadRaTitle(row, tracker);
    });
    if (tracker.Stopped)
    {
        printf("metadata: RetroAchievements art stopped for this run (failures in a row, or asked to slow down)\n");
        fflush(stdout);
    }
}

RaGameRow MetadataSync::DownloadRaArt(RaGameRow row, ArtTracker& tracker)
{
    for (;;)
    {
        int kind = ChooseArt(row);
        if (kind < 0 || RaAborted())
            return row;
        {
            std::lock_guard guard(Data);
            if (RaFiles.count({row.GameId, kind}))
                return row;
        }
        int clearCount = ClearCount;
        std::vector<uint8_t> bytes;
        int status = DownloadRaImage(ImagePath(row, kind), bytes);
        SaveResult saved = status == 200 ? SaveArt(MediaDir / "ra" / std::to_string(row.GameId) / (std::string(ArtKindName(kind)) + ".png"), bytes,
            clearCount) : SaveResult::Failed;
        if (saved == SaveResult::Saved)
        {
            std::lock_guard guard(Data);
            RaFiles[{row.GameId, kind}] = NewStamp();
        }
        ArtAction action = tracker.ActionFor(DecideArtOutcome(status, saved == SaveResult::Saved, saved == SaveResult::NotAnImage));
        printf("metadata: game %lld %s art: %s\n", (long long)row.GameId, ArtKindName(kind), saved == SaveResult::Saved ? "saved"
            : action == ArtAction::TryNextKind ? "unavailable, the next kind" : action == ArtAction::StopDownloads ? "failed, stopping" : "failed");
        fflush(stdout);
        if (saved == SaveResult::Saved)
            Publish(false);
        if (action != ArtAction::TryNextKind)
            return row;
        row = WithoutImage(row, kind);
        StoreGame(row);
    }
}

// the title screen, which the game may have as its art already; if it fails for good only its own path goes
void MetadataSync::DownloadRaTitle(const RaGameRow& row, ArtTracker& tracker)
{
    if (row.ImageTitle.empty())
        return;
    {
        std::lock_guard guard(Data);
        if (RaFiles.count({row.GameId, kArtTitle}))
            return;
    }
    int clearCount = ClearCount;
    std::vector<uint8_t> bytes;
    int status = DownloadRaImage(row.ImageTitle, bytes);
    SaveResult saved = status == 200 ? SaveArt(MediaDir / "ra" / std::to_string(row.GameId) / "title.png", bytes, clearCount) : SaveResult::Failed;
    if (saved == SaveResult::Saved)
    {
        std::lock_guard guard(Data);
        RaFiles[{row.GameId, kArtTitle}] = NewStamp();
    }
    ArtAction action = tracker.ActionFor(DecideArtOutcome(status, saved == SaveResult::Saved, saved == SaveResult::NotAnImage));
    printf("metadata: game %lld title screen: %s\n", (long long)row.GameId, saved == SaveResult::Saved ? "saved" : "failed");
    fflush(stdout);
    if (saved == SaveResult::Saved)
        Publish(false);
    if (action == ArtAction::TryNextKind)
    {
        // the row as it is now (the box art's own may have gone meanwhile)
        RaGameRow now;
        {
            std::lock_guard guard(Data);
            auto it = Games.find(row.GameId);
            now = it != Games.end() ? it->second : row;
        }
        StoreGame(WithoutImage(now, kArtTitle));
    }
}

}
