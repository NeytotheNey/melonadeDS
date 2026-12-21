#include "MetadataArtRules.h"

namespace Frontend
{

const std::string& ImagePath(const RaGameRow& row, int kind)
{
    return kind == kArtBox ? row.ImageBoxArt : kind == kArtTitle ? row.ImageTitle : row.ImageIcon;
}

// the one image a game's tile uses: box art, else the title screen, else the icon (the app's chooseArt); -1 for none
int ChooseArt(const RaGameRow& row)
{
    for (int kind = 0; kind < kArtKinds; kind++)
    {
        if (!ImagePath(row, kind).empty())
            return kind;
    }
    return -1;
}

// the app's withoutImage: forgets an image that will never work and clears the fetch time so a manual refresh fetches the game again
RaGameRow WithoutImage(RaGameRow row, int kind)
{
    row.FetchedAt = 0;
    (kind == kArtBox ? row.ImageBoxArt : kind == kArtTitle ? row.ImageTitle : row.ImageIcon).clear();
    return row;
}

// the app's isArtOutdated
bool IsArtOutdated(const RaGameRow* previous, const RaGameRow& next)
{
    if (!previous)
        return false;
    bool titleOutdated = !previous->ImageTitle.empty() && previous->ImageTitle != next.ImageTitle;
    int before = ChooseArt(*previous);
    if (before < 0)
        return titleOutdated;
    int after = ChooseArt(next);
    return titleOutdated || after < 0 || ImagePath(*previous, before) != ImagePath(next, after);
}

// a refresh that fails or no longer finds the game keeps what the card shows (the app's withStatus)
RaGameRow WithStatus(const RaGameRow* previous, int64_t gameId, int status, int64_t now)
{
    RaGameRow row = previous ? *previous : RaGameRow();
    row.GameId = gameId;
    row.FetchStatus = status;
    row.FetchedAt = now;
    return row;
}

// the region a game code's last letter stands for, as No-Intro names it
const char* RegionWord(const std::string& gameCode)
{
    if (gameCode.size() < 4)
        return "";
    switch (gameCode[3])
    {
    case 'E': case 'L': case 'O': return "USA";
    case 'P': case 'W': case 'X': case 'Y': case 'Z': case 'V': return "Europe";
    case 'J': return "Japan";
    case 'K': return "Korea";
    case 'C': return "China";
    case 'U': return "Australia";
    case 'D': return "Germany";
    case 'F': return "France";
    case 'I': return "Italy";
    case 'S': return "Spain";
    case 'H': return "Netherlands";
    default: return "";
    }
}

// a DAT entry that isn't the retail game
bool IsOddRelease(const std::string& name)
{
    for (const char* tag : {"(Demo", "(Kiosk", "(Beta", "(Proto", "(Sample", "(Pirate", "(Unl"})
    {
        if (name.find(tag) != std::string::npos)
            return true;
    }
    return false;
}

// what a finished download attempt says (the app's decideArtOutcome); [status]: the HTTP status, or a negative Http error
ArtOutcome DecideArtOutcome(int status, bool saved, bool notAnImage)
{
    if (status == 200)
        return saved ? ArtOutcome::Saved : notAnImage ? ArtOutcome::NotAnImage : ArtOutcome::Inconclusive;
    switch (status)
    {
    case -100: return ArtOutcome::Inconclusive;     // cancelled
    case -101: return ArtOutcome::ImageUnavailable; // too large, or not a plain image path
    case -102: return ArtOutcome::HostProblem;      // no connection, timed out, or a page instead of an image
    case 404: case 410: return ArtOutcome::ImageUnavailable;
    case 429: return ArtOutcome::RateLimited;
    // a 403 can be a block, and a redirect is never followed, so it would otherwise just fail quietly on every run
    default: return ArtOutcome::HostProblem;
    }
}

}
