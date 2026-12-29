#include "LanRun.h"

#include <algorithm>
#include <cstdio>

#include "LanSession.h"

using MelonDSAndroid::LanSession;
using MelonDSAndroid::LanState;

namespace Frontend
{

namespace
{

constexpr std::chrono::seconds LOG_INTERVAL {5};

const char* StateName(LanState state)
{
    switch (state)
    {
    case LanState::Idle: return "off";
    case LanState::Discovering: return "discovering";
    case LanState::Connecting: return "connecting";
    case LanState::Hosting: return "hosting";
    case LanState::Joined: return "joined";
    case LanState::Lost: return "lost";
    }
    return "unknown";
}

double Milliseconds(std::chrono::nanoseconds time)
{
    return std::chrono::duration<double, std::milli>(time).count();
}

}

bool StartLan(LanSession& session, const LanOptions& options, const std::string& playerName)
{
    bool started = options.HostPlayers > 0 ? session.host(playerName, options.HostPlayers) : session.join(playerName, options.JoinAddress);
    if (started)
        printf("lan: %s\n", StateName(session.getState()));
    else
        fprintf(stderr, "lan: couldn't %s\n", options.HostPlayers > 0 ? "host" : "join");
    return started;
}

void LanLog::AfterFrame(LanSession& session)
{
    auto now = Clock::now();
    if (Frames++ > 0)
        LongestFrame = std::max(LongestFrame, now - LastFrame);
    else
        LastPrint = now;
    LastFrame = now;
    if (now - LastPrint < LOG_INTERVAL)
        return;

    Print(session, std::chrono::duration<double>(now - LastPrint).count());
    LastPrint = now;
    LongestFrame = {};
    Frames = 1;
}

void LanLog::Print(LanSession& session, double seconds)
{
    MelonDSAndroid::LanStats stats = session.takeStats();
    int players = 0;
    unsigned ping = 0;
    for (const MelonDSAndroid::LanPlayer& player : session.getPlayers())
    {
        players += !player.isConnecting;
        ping = std::max(ping, (unsigned)player.pingMs);
    }
    printf("lan: %s, players %d, round trip %u ms, %.2f fps, longest frame %.1f ms, commands %d, replies expected %d missed %d, timeouts %d, "
        "receive %.2f ms/frame, max %.1f ms\n",
        StateName(session.getState()), players, ping, (Frames - 1) / seconds, Milliseconds(LongestFrame), stats.commandsSent, stats.repliesExpected,
        stats.repliesMissed, stats.receiveTimeouts, Milliseconds(stats.receiveTime) / std::max(stats.frames, 1), Milliseconds(stats.maxFrameReceiveTime));
    fflush(stdout);
}

}
