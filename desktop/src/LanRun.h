// --lan-host and --lan-join: a multiplayer session from the command line, and its log line.
#pragma once

#include <chrono>
#include <string>

namespace MelonDSAndroid { class LanSession; }

namespace Frontend
{

struct LanOptions
{
    int HostPlayers = 0;     // --lan-host: the most players, 0 without it
    std::string JoinAddress; // --lan-join
    bool IsOn() const { return HostPlayers > 0 || !JoinAddress.empty(); }
};

// Hosts or joins as [options] say, blocking until that worked or failed.
bool StartLan(MelonDSAndroid::LanSession& session, const LanOptions& options, const std::string& playerName);

// The session's numbers every few seconds; emulator thread.
class LanLog
{
public:
    void AfterFrame(MelonDSAndroid::LanSession& session);

private:
    using Clock = std::chrono::steady_clock;
    void Print(MelonDSAndroid::LanSession& session, double seconds);

    Clock::time_point LastPrint, LastFrame;
    Clock::duration LongestFrame {};
    int Frames = 0;
};

}
