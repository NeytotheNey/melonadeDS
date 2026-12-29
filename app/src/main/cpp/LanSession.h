#ifndef LANSESSION_H
#define LANSESSION_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "types.h"

namespace melonDS
{
class LAN;
}

namespace MelonDSAndroid
{

enum class LanState
{
    Idle,
    Discovering,
    Connecting,
    Hosting,
    Joined,
    // The host ended the session or can't be reached anymore; leave() or a new session clears it
    Lost,
};

struct LanPlayer
{
    std::string name;
    bool isHost;
    bool isLocal;
    // Not in the session yet
    bool isConnecting;
    melonDS::u32 pingMs;
};

struct LanGame
{
    std::string address;
    std::string name;
    int playerCount;
    int maxPlayers;
};

// What the emulator thread sent and waited for since the last takeStats()
struct LanStats
{
    int frames = 0;
    int commandsSent = 0;
    int repliesExpected = 0;
    int repliesMissed = 0;
    int receiveTimeouts = 0;
    std::chrono::nanoseconds receiveTime {};
    std::chrono::nanoseconds maxFrameReceiveTime {};
};

/** A DS game's local wireless over the network: one session at a time, which a MelonInstance owns and closes. */
class LanSession
{
public:
    // [onChanged] hears when a session, a join or a discovery starts (true) or ends (false); any thread, and it may not call back
    explicit LanSession(std::function<void(bool isOn)> onChanged = nullptr);
    LanSession(const LanSession&) = delete;
    LanSession& operator=(const LanSession&) = delete;
    ~LanSession();

    // For the UI, any thread. The first three fail while a session is on, and after close().
    bool host(const std::string& playerName, int maxPlayers);
    // Blocks for up to 5 s, or longer for a host name that has to be looked up; leave() makes it fail soon
    bool join(const std::string& playerName, const std::string& address);
    bool startDiscovery();
    void stopDiscovery();
    // Ends the session, a join or the discovery; blocks for up to 0.2 s until the other players know
    void leave();
    // leave() for good, as the game ends
    void close();
    LanState getState() const { return state.load(); }
    // Whether other players are, or are about to be, in the game
    bool isLinked() const;
    // A copy made at least ten times a second, so this never waits for the emulator thread
    std::vector<LanPlayer> getPlayers();
    std::vector<LanGame> getGames();

    // [source] says, on the emulator thread, whether something waits for its frame to end: a pause, a stop or a command
    void setFrameAwaited(std::function<bool()> source);

    // For the emulator thread: once before each frame, then the core's Platform::MP_* calls
    void process();
    void begin();
    void end();
    int sendPacket(melonDS::u8* data, int length, melonDS::u64 timestamp);
    int receivePacket(melonDS::u8* data, melonDS::u64* timestamp);
    int sendCommand(melonDS::u8* data, int length, melonDS::u64 timestamp);
    int sendReply(melonDS::u8* data, int length, melonDS::u64 timestamp, melonDS::u16 aid);
    // The reply to the command after the one of [lastCommand], before that command is here
    int sendEarlyReply(melonDS::u8* data, int length, melonDS::u64 timestamp, melonDS::u16 aid, melonDS::u64 lastCommand);
    int sendAck(melonDS::u8* data, int length, melonDS::u64 timestamp);
    int receiveHostPacket(melonDS::u8* data, melonDS::u64* timestamp);
    melonDS::u16 receiveReplies(melonDS::u8* data, melonDS::u64 timestamp, melonDS::u16 aidMask);
    LanStats takeStats();
    /**
     * Emulator thread: whether the DS follows a host's clock, whose frames it waits for. A frame limit on top of that only
     * makes it late, and then the host waits for it in every frame.
     */
    bool isPacedByHost() const;
    /** Emulator thread: how long this frame waited for other players so far; no work of the device's own. */
    std::chrono::nanoseconds getFrameWaitTime() const;

private:
    // Replaces what's there with nothing and goes to [next]; false when a session is on or the game has ended
    bool startConnecting(LanState next, int& ticket);
    // Makes [connected] the session's, or drops it when it's null or the player left since startConnecting()
    bool finishConnecting(int ticket, std::unique_ptr<melonDS::LAN> connected, LanState next);
    void stopSession(bool isClosing);
    // With [lock] held; what it gives says goodbye as it's destroyed, for up to 0.2 s, so that comes after the lock
    std::unique_ptr<melonDS::LAN> takeSession();
    // The rest are called with [lock] held
    void setState(LanState next);
    bool canUseLan();
    void addReceiveTime(std::chrono::steady_clock::time_point start);
    void updatePlayers();
    void runIdleThread();

    // Guards [lan] and everything below it but the atomics and [players]
    std::mutex lock;
    std::unique_ptr<melonDS::LAN> lan;
    std::thread idleThread;
    std::condition_variable idleWake;
    bool isClosed = false;
    // Counts the sessions and leaves, so a join knows whether it's still wanted; written with [lock] held
    std::atomic_int connectTicket = 0;
    // The DS's own wifi, and whether [lan] was told that it's on
    bool isWifiOn = false;
    // The emulator thread used [lan] since the idle thread last looked
    bool isEmulatorActive = false;
    // The DS took a frame from this session: it has to, before it can follow a host in it
    bool hasTakenFrame = false;
    LanStats stats;
    std::atomic<std::chrono::nanoseconds> frameReceiveTime {};
    // Written by the emulator thread, and with [lock] held as a session starts
    std::atomic_int framesSinceHostFrame = 0;
    std::function<bool()> isFrameAwaited;

    const std::function<void(bool isOn)> onChanged;
    std::atomic<LanState> state = LanState::Idle;
    // Whether the emulator thread has a session to use, so it takes no lock without one
    std::atomic_bool isOn = false;

    std::mutex playersLock;
    std::vector<LanPlayer> players;
};

}

#endif //LANSESSION_H
