// The metadata sync's art rules: which image a game shows, when its art is outdated, and what a download's outcome means.
#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "MetadataSyncInternal.h"

namespace Frontend
{

const std::string& ImagePath(const RaGameRow& row, int kind);
int ChooseArt(const RaGameRow& row);
RaGameRow WithoutImage(RaGameRow row, int kind);
bool IsArtOutdated(const RaGameRow* previous, const RaGameRow& next);
RaGameRow WithStatus(const RaGameRow* previous, int64_t gameId, int status, int64_t now);
const char* RegionWord(const std::string& gameCode);
bool IsOddRelease(const std::string& name);

// what a download attempt says about the image and about the host (the app's ArtOutcome)
enum class ArtOutcome { Saved, Inconclusive, ImageUnavailable, NotAnImage, HostProblem, RateLimited };
enum class ArtAction { Done, TryNextKind, StopDownloads };

// Turns download outcomes into actions so a CDN block or blanket 404 cannot clear all art paths.
struct MetadataSync::ArtTracker
{
    std::mutex M;
    int ConsecutiveFailures = 0;
    bool SavedAny = false;
    std::atomic<bool> Stopped = false;

    bool ShouldRetry()
    {
        std::lock_guard g(M);
        return Stopped && SavedAny;
    }

    ArtAction ActionFor(ArtOutcome outcome)
    {
        std::lock_guard g(M);
        if (outcome == ArtOutcome::Saved)
            SavedAny = true;
        if (Stopped)
            return ArtAction::StopDownloads;
        auto countFailure = [&]
        {
            ConsecutiveFailures++;
            Stopped = ConsecutiveFailures >= kMaxConsecutiveArtFailures;
            return Stopped.load();
        };
        switch (outcome)
        {
        case ArtOutcome::Saved: ConsecutiveFailures = 0; return ArtAction::Done;
        case ArtOutcome::Inconclusive: return ArtAction::Done;
        case ArtOutcome::ImageUnavailable:
        case ArtOutcome::NotAnImage: return countFailure() ? ArtAction::StopDownloads : ArtAction::TryNextKind;
        case ArtOutcome::HostProblem: return countFailure() ? ArtAction::StopDownloads : ArtAction::Done;
        case ArtOutcome::RateLimited: Stopped = true; return ArtAction::StopDownloads;
        }
        return ArtAction::Done;
    }
};

// Holds "not found" answers until the API proves to work, since ids come from RA's own library.
struct MetadataSync::NotFoundHoldBack
{
    std::vector<RaGameRow> Held;
    bool Hold(const RaGameRow& row)
    {
        Held.push_back(row);
        return (int)Held.size() >= kMaxConsecutiveNotFounds;
    }
    std::set<int64_t> HeldIds() const
    {
        std::set<int64_t> ids;
        for (const RaGameRow& r : Held)
            ids.insert(r.GameId);
        return ids;
    }
    std::vector<RaGameRow> Release() { return std::exchange(Held, {}); }
    std::vector<RaGameRow> ReleaseAsFailed()
    {
        std::vector<RaGameRow> rows = Release();
        for (RaGameRow& r : rows)
            r.FetchStatus = RaGameRow::kFailed;
        return rows;
    }
};

ArtOutcome DecideArtOutcome(int status, bool saved, bool notAnImage);

}
