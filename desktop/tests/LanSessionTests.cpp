// Multiplayer sessions over 127.0.0.1, without the emulator: two real ones, and one with a host that sends nonsense
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "LanSession.h"
#include "Test.h"
#include "net/LAN.h"

using namespace melonDS;
using MelonDSAndroid::LanPlayer;
using MelonDSAndroid::LanSession;
using MelonDSAndroid::LanState;

namespace
{

const std::string LOCALHOST = "127.0.0.1";
constexpr int LAN_PORT = 7064;
// Below ENet's shortest timeout (5 s), so a goodbye that wasn't sent fails a test
constexpr std::chrono::seconds WAIT_LIMIT {3};

bool WaitUntil(const std::function<bool()>& isDone)
{
    auto end = std::chrono::steady_clock::now() + WAIT_LIMIT;
    while (!isDone())
    {
        if (std::chrono::steady_clock::now() > end)
            return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return true;
}

int ConnectedPlayers(LanSession& session)
{
    int count = 0;
    for (const LanPlayer& player : session.getPlayers())
        count += !player.isConnecting;
    return count;
}

// What a DS does before it follows another one: it takes a frame from it
bool TakesFrame(LanSession& from, LanSession& to)
{
    u8 frame[46] = {}, data[2048];
    u64 timestamp;
    bool hasTaken = WaitUntil([&]
    {
        from.sendPacket(frame, sizeof(frame), 1000);
        return to.receivePacket(data, &timestamp) > 0;
    });
    while (to.receivePacket(data, &timestamp) > 0)
        ;
    return hasTaken;
}

// The protocol's port is fixed, so another copy on this computer can have it
bool HostOrSkip(LanSession& session, int maxPlayers)
{
    if (session.host("Host", maxPlayers))
        return true;
    std::printf("skipped: port %d is in use\n", LAN_PORT);
    return false;
}

// A host made of raw ENet, to send what a real one never would
struct FakeHost
{
    ENetHost* Host = nullptr;
    ENetPeer* Guest = nullptr;

    explicit FakeHost(int port = LAN_PORT)
    {
        enet_initialize();
        ENetAddress address;
        address.host = ENET_HOST_ANY;
        address.port = (u16)port;
        Host = enet_host_create(&address, 16, 2, 0, 0);
    }
    ~FakeHost()
    {
        if (Host)
            enet_host_destroy(Host);
        enet_deinitialize();
    }

    // Another guest as raw ENet, connected to the first one from its address; for that it leaves the host's port alone
    bool ConnectTo(ENetAddress address)
    {
        Guest = enet_host_connect(Host, &address, 2, 0);
        ENetEvent event;
        bool isConnected = enet_host_service(Host, &event, 1000) > 0 && event.type == ENET_EVENT_TYPE_CONNECT;
        enet_host_flush(Host);
        return isConnected;
    }

    // Runs the connection for [time], and notes the guest once it's there
    void Run(int time)
    {
        ENetEvent event;
        while (enet_host_service(Host, &event, time) > 0)
        {
            if (event.type == ENET_EVENT_TYPE_CONNECT)
            {
                Guest = event.peer;
                return;
            }
            if (event.type == ENET_EVENT_TYPE_RECEIVE)
                enet_packet_destroy(event.packet);
        }
    }

    void Send(int channel, const std::vector<u8>& data)
    {
        enet_peer_send(Guest, channel, enet_packet_create(data.data(), data.size(), ENET_PACKET_FLAG_RELIABLE));
        enet_host_flush(Host);
    }
};

std::vector<u8> ClientInit(u8 id, u8 maxPlayers)
{
    return {1, 'L', 'A', 'N', 'P', 1, 0, 0, 0, id, maxPlayers};
}

std::vector<u8> PlayerList(const std::vector<LAN::Player>& players)
{
    std::vector<u8> data(2 + 16 * sizeof(LAN::Player));
    data[0] = 3;
    data[1] = (u8)players.size();
    memcpy(&data[2], players.data(), players.size() * sizeof(LAN::Player));
    return data;
}

LAN::Player MakePlayer(int id, u32 status)
{
    LAN::Player player {};
    player.ID = id;
    memset(player.Name, 'x', sizeof(player.Name));
    memcpy(&player.Status, &status, sizeof(status));
    return player;
}

std::vector<u8> MpFrame(u32 sender, u32 type, u32 length, const std::string& text)
{
    MPPacketHeader header {0x4946494E, sender, type, length, 1000};
    std::vector<u8> data(sizeof(header));
    memcpy(data.data(), &header, sizeof(header));
    data.insert(data.end(), text.begin(), text.end());
    return data;
}

}

// The idle threads alone keep these two connected, as nothing calls process()
TEST(LanSession, guestJoinsAndLeaves)
{
    LanSession host, guest;
    if (!HostOrSkip(host, 2))
        return;
    CHECK(host.getState() == LanState::Hosting);
    CHECK(!host.host("Again", 2));
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(guest.getState() == LanState::Joined);
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2 && ConnectedPlayers(guest) == 2; }));

    std::vector<LanPlayer> players = guest.getPlayers();
    CHECK(players[0].name == "Host" && players[0].isHost && !players[0].isLocal);
    CHECK(players[1].name == "Guest" && !players[1].isHost && players[1].isLocal);

    guest.leave();
    CHECK(guest.getState() == LanState::Idle);
    CHECK_EQ(0, ConnectedPlayers(guest));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 1; }));
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2; }));
}

TEST(LanSession, guestNoticesThatTheHostLeft)
{
    std::atomic_int guestStarts = 0, guestEnds = 0;
    LanSession host, guest([&](bool isOn) { isOn ? guestStarts++ : guestEnds++; });
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    host.leave();
    CHECK(WaitUntil([&] { return guest.getState() == LanState::Lost; }));
    CHECK(guestStarts == 1 && guestEnds == 1);
    u8 data[2048];
    u64 timestamp;
    CHECK_EQ(-1, guest.receiveHostPacket(data, &timestamp));
    // and it can host in turn
    CHECK(guest.host("Guest", 2));
}

// A paused DS asks for its host's next frame only after the session changed, and would wait for it forever
TEST(LanSession, hostOfAnEarlierSessionIsGone)
{
    LanSession host, guest;
    u8 data[2048];
    u64 timestamp;
    auto follows = [&] { return guest.receiveHostPacket(data, &timestamp) >= 0; };
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(TakesFrame(host, guest));
    CHECK(follows());

    guest.leave();
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(!follows());
    // connects to the DS again, as in a first session
    CHECK(TakesFrame(host, guest));
    CHECK(follows() && follows());

    host.leave();
    CHECK(WaitUntil([&] { return guest.getState() == LanState::Lost; }));
    CHECK(host.host("Host", 2));
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(!follows());
    CHECK(TakesFrame(host, guest));
    CHECK(follows());

    host.leave();
    guest.leave();
    CHECK(guest.host("Guest", 2));
    CHECK(!follows());
}

TEST(LanSession, fullSessionTakesNoOneElse)
{
    LanSession host, guest, late;
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(!late.join("Late", LOCALHOST));
    CHECK(late.getState() == LanState::Idle);
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2; }));
}

TEST(LanSession, closedSessionStartsNoMore)
{
    LanSession session;
    if (!HostOrSkip(session, 2))
        return;
    session.close();
    CHECK(session.getState() == LanState::Idle);
    CHECK(!session.host("Host", 2));
    CHECK(!session.join("Guest", LOCALHOST));
}

// The host never answers, so the join would block for seconds
TEST(LanSession, leaveEndsAJoin)
{
    FakeHost silent;
    LanSession session;
    std::future<bool> joined = std::async(std::launch::async, [&] { return session.join("Guest", LOCALHOST); });
    CHECK(WaitUntil([&] { return session.getState() == LanState::Connecting; }));
    session.leave();
    CHECK(session.getState() == LanState::Idle);
    CHECK(joined.wait_for(std::chrono::seconds(1)) == std::future_status::ready);
    CHECK(!joined.get());
    CHECK(session.getState() == LanState::Idle);
}

// Guests look for each other on the host's port, which on one computer is the host itself: it may not count them twice
TEST(LanSession, threePlayersOnOneComputer)
{
    LanSession host, first, second;
    if (!HostOrSkip(host, 4))
        return;
    CHECK(first.join("First", LOCALHOST));
    CHECK(second.join("Second", LOCALHOST));
    auto hasThree = [](LanSession& session) { return session.getPlayers().size() == 3 && ConnectedPlayers(session) == 3; };
    CHECK(WaitUntil([&] { return hasThree(host) && hasThree(first) && hasThree(second); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    CHECK(hasThree(host) && hasThree(first) && hasThree(second));

    first.leave();
    CHECK(WaitUntil([&] { return host.getPlayers().size() == 2 && second.getPlayers().size() == 2; }));
    CHECK(second.getState() == LanState::Joined);
}

// Both DS have their wifi on before there's a session
TEST(LanSession, commandsAndRepliesGoAcross)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2 && ConnectedPlayers(guest) == 2; }));

    std::string command = "command", reply = "reply";
    std::future<u16> replies = std::async(std::launch::async, [&]
    {
        std::vector<u8> data(15 * 1024);
        u16 result = 0;
        // the first ones can go before the guest listens
        WaitUntil([&]
        {
            host.process();
            host.sendCommand((u8*)command.data(), (int)command.size(), 1000);
            result = host.receiveReplies(data.data(), 1000, 1 << 1);
            return result != 0;
        });
        return !memcmp(data.data(), reply.data(), reply.size()) ? result : (u16)0;
    });

    u8 data[2048];
    u64 timestamp = 0;
    CHECK(WaitUntil([&] { return guest.receivePacket(data, &timestamp) == (int)command.size(); }));
    CHECK_EQ(1000, (int)timestamp);
    // the host is known to be on, or this would be -1
    CHECK(guest.receiveHostPacket(data, &timestamp) >= 0);
    CHECK_EQ((int)reply.size(), guest.sendReply((u8*)reply.data(), (int)reply.size(), 1000, 1));
    CHECK_EQ(1 << 1, (int)replies.get());

    MelonDSAndroid::LanStats stats = host.takeStats();
    CHECK(stats.commandsSent > 0);
    CHECK_EQ(stats.commandsSent, stats.repliesExpected);
    CHECK_EQ(stats.repliesExpected - 1, stats.repliesMissed);
}

// A guest's reply that comes before the command for it: the host has it without the guest answering
TEST(LanSession, earlyReplyIsForTheNextCommandOnly)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2 && ConnectedPlayers(guest) == 2; }));

    std::string command = "command", early = "early reply";
    u8 data[2048];
    std::vector<u8> replies(15 * 1024);
    u64 timestamp = 0;
    auto sendCommand = [&](u64 time) { host.sendCommand((u8*)command.data(), (int)command.size(), time); };
    auto sendEarly = [&](u64 time, u64 lastCommand) { return guest.sendEarlyReply((u8*)early.data(), (int)early.size(), time, 1, lastCommand); };

    // until both know that the other one takes part, and the guest which player's DS is the host
    u64 last = 1000;
    CHECK(WaitUntil([&]
    {
        host.process();
        guest.process();
        sendCommand(++last);
        while (guest.receivePacket(data, &timestamp) > 0 && timestamp != last)
            ;
        return timestamp == last && sendEarly(last + 5, last) > 0;
    }));

    sendCommand(last + 10);
    CHECK_EQ(1 << 1, (int)host.receiveReplies(replies.data(), last + 10, 1 << 1));
    CHECK(!memcmp(replies.data(), early.data(), early.size()));

    // used up
    sendCommand(last + 20);
    CHECK_EQ(0, (int)host.receiveReplies(replies.data(), last + 20, 1 << 1));
    // from a guest that missed the last command
    CHECK(sendEarly(last + 25, last + 10) > 0);
    sendCommand(last + 30);
    CHECK_EQ(0, (int)host.receiveReplies(replies.data(), last + 30, 1 << 1));
    // set only after the command was sent
    CHECK(sendEarly(last + 45, last + 30) > 0);
    sendCommand(last + 40);
    CHECK_EQ(0, (int)host.receiveReplies(replies.data(), last + 40, 1 << 1));
}

// The host can have an early reply for the first command of a guest's pause, and then counts it as received
TEST(LanSession, pausedGuestKeepsTheFirstCommand)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2 && ConnectedPlayers(guest) == 2; }));

    std::string command = "command", ack = "ack";
    u8 data[2048];
    u64 timestamp = 0;
    u64 last = 1000;
    CHECK(WaitUntil([&]
    {
        host.process();
        guest.process();
        host.sendCommand((u8*)command.data(), (int)command.size(), ++last);
        while (guest.receivePacket(data, &timestamp) > 0 && timestamp != last)
            ;
        return timestamp == last;
    }));

    // longer than a frame waits in play, and than the time after which the session sees the pause
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    for (u64 time : {2000, 3000, 4000})
    {
        host.sendCommand((u8*)command.data(), (int)command.size(), time);
        host.sendAck((u8*)ack.data(), (int)ack.size(), time + 1);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    CHECK_EQ((int)command.size(), guest.receiveHostPacket(data, &timestamp));
    CHECK_EQ(2000, (int)timestamp);
    CHECK_EQ((int)ack.size(), guest.receiveHostPacket(data, &timestamp));
    CHECK_EQ(2001, (int)timestamp);
    CHECK_EQ(0, guest.receiveHostPacket(data, &timestamp));
    host.sendCommand((u8*)command.data(), (int)command.size(), 5000);
    CHECK_EQ((int)command.size(), guest.receiveHostPacket(data, &timestamp));
    CHECK_EQ(5000, (int)timestamp);
}

TEST(LanSession, guestIsPacedByTheHostWhileItFollowsIt)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(!guest.isPacedByHost());
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2 && ConnectedPlayers(guest) == 2; }));

    std::string command = "command";
    u8 data[2048];
    u64 timestamp = 0;
    CHECK(WaitUntil([&]
    {
        host.process();
        guest.process();
        host.sendCommand((u8*)command.data(), (int)command.size(), 1000);
        return guest.receivePacket(data, &timestamp) > 0;
    }));
    CHECK(WaitUntil([&]
    {
        host.sendCommand((u8*)command.data(), (int)command.size(), 2000);
        return guest.receiveHostPacket(data, &timestamp) > 0;
    }));
    CHECK(guest.isPacedByHost());
    CHECK(!host.isPacedByHost());
    for (int i = 0; i < 4; i++)
        guest.process();
    CHECK(!guest.isPacedByHost());
}

// The host DS only listens for a moment after each beacon, up to 200 ms after the guest asked
TEST(LanSession, requestToConnectWaitsForTheHost)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2; }));

    // the core's 12 bytes, a header of 24 with the frame's type, and the authentication's step
    std::vector<u8> beacon(46), request(46);
    beacon[12] = 0x80;
    request[12] = 0xB0;
    request[38] = 1;
    guest.sendPacket(beacon.data(), (int)beacon.size(), 1000);
    guest.sendPacket(request.data(), (int)request.size(), 1000);
    for (int i = 0; i < 20; i++)
    {
        host.process();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    u8 data[2048];
    u64 timestamp;
    CHECK_EQ((int)request.size(), host.receivePacket(data, &timestamp));
    CHECK_EQ(0xB0, (int)data[12]);
    CHECK_EQ(0, host.receivePacket(data, &timestamp));
}

// A third DS asks to join while the host's DS waits for the second one's replies
TEST(LanSession, requestToConnectOutlivesAWaitForReplies)
{
    LanSession host, guest, late;
    host.begin();
    guest.begin();
    late.begin();
    if (!HostOrSkip(host, 3))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(late.join("Late", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 3; }));

    std::vector<u8> request(46), replies(15 * 1024);
    request[12] = 0xB0;
    request[38] = 1;
    host.process();
    late.sendPacket(request.data(), (int)request.size(), 1000);
    CHECK_EQ(0, (int)host.receiveReplies(replies.data(), 1000, 1 << 1));

    u8 data[2048];
    u64 timestamp;
    CHECK_EQ((int)request.size(), host.receivePacket(data, &timestamp));
    CHECK_EQ(0, host.receivePacket(data, &timestamp));
}

// One that floods the host with frames that are no replies, some of them requests to connect
TEST(LanSession, floodingPeerHoldsNoCallUp)
{
    LanSession host, guest;
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2; }));
    CHECK(TakesFrame(guest, host));

    std::atomic_bool isDone = false;
    std::thread flood([&]
    {
        std::vector<u8> beacon(46), request(46);
        beacon[12] = 0x80;
        request[12] = 0xB0;
        request[38] = 1;
        for (int i = 0; !isDone; i++)
        {
            std::vector<u8>& frame = i % 4 ? beacon : request;
            guest.sendPacket(frame.data(), (int)frame.size(), 1000);
            // as many as one player can send, and still some room for the others' tests
            if (i % 16 == 0)
                std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
    });
    std::vector<u8> data(15 * 1024);
    u64 timestamp;
    auto longest = std::chrono::steady_clock::duration::zero();
    auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(600);
    while (std::chrono::steady_clock::now() < end)
    {
        auto start = std::chrono::steady_clock::now();
        CHECK_EQ(0, (int)host.receiveReplies(data.data(), 1000, 1 << 1));
        longest = std::max(longest, std::chrono::steady_clock::now() - start);
        start = std::chrono::steady_clock::now();
        host.process();
        (void)host.receiveHostPacket(data.data(), &timestamp);
        longest = std::max(longest, std::chrono::steady_clock::now() - start);
    }
    isDone = true;
    flood.join();
    CHECK(longest < std::chrono::milliseconds(150));
}

// A guest that says it's the host: its player list and its frames in the host's name don't count
TEST(LanSession, guestCannotActAsAnother)
{
    FakeHost host, other(0);
    if (!host.Host)
    {
        std::printf("skipped: port %d is in use\n", LAN_PORT);
        return;
    }
    LanSession guest;
    std::future<bool> joined = std::async(std::launch::async, [&] { return guest.join("Guest", LOCALHOST); });
    host.Run(3000);
    host.Send(0, ClientInit(1, 4));
    host.Run(100);
    CHECK(joined.get());
    LAN::Player second = MakePlayer(2, 1);
    second.Address = host.Guest->address.host;
    host.Send(0, PlayerList({MakePlayer(0, 2), MakePlayer(1, 1), second}));
    host.Run(100);
    CHECK(WaitUntil([&] { return guest.getPlayers().size() == 3; }));
    CHECK(other.ConnectTo(host.Guest->address));

    other.Send(0, PlayerList({MakePlayer(0, 2)}));
    other.Run(200);
    CHECK_EQ(3, (int)guest.getPlayers().size());

    guest.begin();
    u8 data[2048];
    u64 timestamp;
    std::string received;
    CHECK(WaitUntil([&]
    {
        other.Send(1, MpFrame(0, 0, 4, "fake"));
        other.Send(1, MpFrame(2, 0, 4, "real"));
        int length = guest.receivePacket(data, &timestamp);
        if (length > 0)
            received.assign((char*)data, length);
        return length > 0;
    }));
    CHECK(received == "real");
}

TEST(LanSession, newPlayerHasNotTheLastOnesName)
{
    LanSession host, guest;
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(WaitUntil([&] { return ConnectedPlayers(host) == 2; }));
    guest.leave();
    CHECK(WaitUntil([&] { return host.getPlayers().size() == 1; }));

    // one that connects and doesn't say who it is
    FakeHost next(0);
    ENetAddress address;
    enet_address_set_host(&address, LOCALHOST.c_str());
    address.port = LAN_PORT;
    CHECK(next.ConnectTo(address));
    CHECK(WaitUntil([&] { return host.getPlayers().size() == 2; }));
    CHECK(host.getPlayers()[1].name.empty());
}

// The host is paused, so this guest's frame waits for it; asked for, the frame has to end soon, but one with a short wait goes on as usual
TEST(LanSession, awaitedFrameStopsWaitingForAPausedHost)
{
    LanSession host, guest;
    std::atomic_bool isAwaited = false;
    guest.setFrameAwaited([&] { return isAwaited.load(); });
    host.begin();
    guest.begin();
    if (!HostOrSkip(host, 2))
        return;
    CHECK(guest.join("Guest", LOCALHOST));
    CHECK(TakesFrame(host, guest));

    u8 data[2048];
    u64 timestamp;
    auto timeOf = [&](int receives)
    {
        guest.process();
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < receives; i++)
            (void)guest.receiveHostPacket(data, &timestamp);
        return std::chrono::steady_clock::now() - start;
    };
    CHECK(timeOf(8) > std::chrono::milliseconds(150));
    isAwaited = true;
    // as many as a DS makes in a frame
    CHECK(timeOf(2000) < std::chrono::milliseconds(300));
    CHECK(guest.getState() == LanState::Joined);
}

TEST(LanSession, searchEndsOnlyASearch)
{
    LanSession host;
    if (!HostOrSkip(host, 2))
        return;
    host.stopDiscovery();
    CHECK(host.getState() == LanState::Hosting);
}

TEST(LanSession, nonsenseFromTheHostIsDropped)
{
    FakeHost host;
    if (!host.Host)
    {
        std::printf("skipped: port %d is in use\n", LAN_PORT);
        return;
    }
    LanSession guest;
    std::future<bool> joined = std::async(std::launch::async, [&] { return guest.join("Guest", LOCALHOST); });
    host.Run(3000);
    CHECK(host.Guest != nullptr);
    host.Send(0, {});
    host.Send(0, {1});
    host.Send(0, ClientInit(0, 2));
    host.Send(0, ClientInit(200, 2));
    host.Send(0, ClientInit(1, 200));
    host.Send(0, ClientInit(1, 2));
    host.Run(100);
    CHECK(joined.get());

    host.Send(0, {});
    host.Send(0, {3, 2, 0});
    host.Send(0, PlayerList({MakePlayer(1000000, 2), MakePlayer(-5, 1), MakePlayer(0, 77)}));
    host.Run(100);
    CHECK(WaitUntil([&] { return guest.getPlayers().size() == 2; }));
    std::vector<LanPlayer> players = guest.getPlayers();
    CHECK_EQ(31, (int)players[0].name.size());
    CHECK(players[0].isHost && !players[0].isLocal);
    CHECK(players[1].isLocal);

    // shorter than a header, from no possible player, longer than it is, and a good one
    u8 data[2048];
    u64 timestamp;
    guest.begin();
    std::string received;
    CHECK(WaitUntil([&]
    {
        host.Send(1, {1, 2, 3});
        host.Send(1, MpFrame(40, 0, 4, "bad1"));
        host.Send(1, MpFrame(0, 0, 4000, "bad2"));
        host.Send(1, MpFrame(0, 0, 4, "good"));
        int length = guest.receivePacket(data, &timestamp);
        if (length > 0)
            received.assign((char*)data, length);
        return length > 0;
    }));
    CHECK(received == "good");
}
