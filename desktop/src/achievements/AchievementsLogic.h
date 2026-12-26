// The thread-free, network-free parts of the RA client, so tests can run them.
#pragma once

#include <cstdint>
#include <string>
#include <variant>

#include "GbaMemoryPeek.h"
#include "rc_client.h"

namespace Frontend
{

// The memory map is in docs/code-notes.md.
struct NdsMemoryView
{
    const uint8_t* MainRam = nullptr;
    uint32_t MainRamMask = 0;
    const uint8_t* Dtcm = nullptr;
    uint32_t DtcmMask = 0;
};

// Reads [numBytes] from [address], wrapped by region mask, little-endian; 0 if outside both regions.
uint32_t ReadNdsMemory(const NdsMemoryView& view, uint32_t address, uint8_t* buffer, uint32_t numBytes);
// The same for a GBA game, by the app's peekGbaMemory: 0 for an address outside its map, and a byte past the map reads 0.
uint32_t ReadGbaMemory(const MelonDSAndroid::GbaMemoryView& view, uint32_t address, uint8_t* buffer, uint32_t numBytes);

// The running console's memory
using ConsoleMemoryView = std::variant<NdsMemoryView, MelonDSAndroid::GbaMemoryView>;

// Strips the rich presence (m=) from a ping body; rc_client has no switch for it.
std::string StripPingRichPresence(const std::string& body);
// the r= field of [body] ("login2", "ping", ...), for the log: never the rest, which has the token or the password
std::string RequestApi(const std::string& body);
// [text] with each whole word [name], in any case, as "(user)": the log mustn't have the user's name
std::string HideName(const std::string& text, const std::string& name);

// Whether a task made for session [madeFor] still applies: the session is [active] and current.
bool IsSameSession(bool active, uint32_t current, uint32_t madeFor);

// What the UI thread hears about, copied out of rc_client's events; unused fields stay empty or 0.
struct AchievementEvent
{
    enum class Type
    {
        // rc_client's events (RC_CLIENT_EVENT_*)
        AchievementTriggered,      // Id, Title, Description, ImageUrl (the badge), Points
        LeaderboardStarted,        // Id, Title, Description
        LeaderboardFailed,         // Id, Title
        LeaderboardSubmitted,      // Id, Title, Display (the score sent)
        ChallengeIndicatorShow,    // Id, ImageUrl
        ChallengeIndicatorHide,    // Id
        ProgressIndicatorShow,     // Id, Title, ImageUrl, Progress, Percent
        ProgressIndicatorHide,
        ProgressIndicatorUpdate,   // as Show
        LeaderboardTrackerShow,    // Id (the tracker's), Display
        LeaderboardTrackerHide,    // Id
        LeaderboardTrackerUpdate,  // Id, Display
        LeaderboardScoreboard,     // Id (the leaderboard's), Display (the score sent), Best, Rank, Entries
        Reset,                     // asks for the console to be reset (hardcore turned on mid-game; never asked for here)
        GameCompleted,             // Title (the game's)
        SubsetCompleted,           // Id, Title, ImageUrl
        ServerError,               // Id (the related achievement or leaderboard), Api, Message, Result
        Disconnected,              // an unlock couldn't be sent and waits (Achievements::HasPendingUnlocks)
        Reconnected,               // every waiting unlock was sent
        // Achievements' own
        LoginSucceeded,            // Title (the display name), Points (hardcore score), SoftcorePoints
        LoginFailed,               // Message
        LoginExpired,              // the saved token isn't valid any more: logged out, the user name kept
        GameLoaded,                // Id (the game), Title, ImageUrl (its icon), Unlocked, Total, Points (unlocked), TotalPoints, Hardcore
        GameHasNoAchievements,     // Id, Title (the game is known, or not, but has nothing to unlock)
        GameLoadFailed,            // Message, Result
    };

    Type Kind = Type::Reset;
    uint32_t Frame = 0;     // the emulator frame it came at (the last frame run, for one that came with a server reply)
    uint32_t Id = 0;
    std::string Title, Description, ImageUrl;
    std::string Progress;   // the measured progress ("12/50", "24%")
    float Percent = 0;
    std::string Display;    // a tracker's or a submitted score's text
    std::string Best;       // the scoreboard's best score
    uint32_t Rank = 0, Entries = 0;
    uint32_t Points = 0, SoftcorePoints = 0, TotalPoints = 0;
    uint32_t Unlocked = 0, Total = 0;
    bool Hardcore = false;
    std::string Api, Message;
    int Result = 0;
};

// Cache file name for a badge URL: last path segment, unsafe characters to _, max 100 bytes, image extension.
std::string BadgeFileName(const std::string& url);
// an achievement's title as the popups show it: without a trailing "[m]" (the missable tag some sets put there) and the spaces before it
std::string TitleWithoutTag(const std::string& title);
// how far a measured achievement is, from rc_client's text ("12/50"), or [percent] of 100 when it's a percentage or can't be read
struct MeasuredProgress { int Value = 0, Target = 0; };
MeasuredProgress ReadMeasuredProgress(const std::string& text, float percent);

// [event] copied, with [frame]; false for a type it doesn't know (rc_client's newer ones)
bool CopyClientEvent(const rc_client_event_t& event, uint32_t frame, AchievementEvent& out);
// the type's name ("achievement triggered"), and one line about [event] for the log
const char* EventTypeName(AchievementEvent::Type type);
std::string DescribeEvent(const AchievementEvent& event);

}
