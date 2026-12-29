#include <algorithm>
#include <bit>
#include <utility>
#include "LanSession.h"
#include "net/LAN.h"

using namespace melonDS;
using std::chrono::steady_clock;

namespace MelonDSAndroid
{

// Well below ENet's shortest timeout (5 s), and above the core's longest single wait (25 ms)
const auto IDLE_INTERVAL = std::chrono::milliseconds(100);
// Once the game is paused: the other players' pings include it
const auto PAUSED_INTERVAL = std::chrono::milliseconds(10);
const int LAN_RECEIVE_TIMEOUT = 25; // ms, as in the core
// A blocking receive that took this long found nothing, as the core counts whole milliseconds
const auto RECEIVE_TIMEOUT = std::chrono::milliseconds(LAN_RECEIVE_TIMEOUT - 1);
// How long a frame that something waits for waits for the host in all: more than between two DS that both run
const auto MAX_AWAITED_TIME = std::chrono::milliseconds(50);
// A game's host asks its guests once per frame; a few frames without that end the guest's following
const int MAX_FRAMES_BETWEEN_HOST_FRAMES = 4;
const int INSTANCE = 0;

LanSession::LanSession(std::function<void(bool isOn)> onChanged) : onChanged(std::move(onChanged))
{
}

LanSession::~LanSession()
{
    close();
    if (idleThread.joinable())
        idleThread.join();
}

bool LanSession::host(const std::string& playerName, int maxPlayers)
{
    int ticket;
    if (!startConnecting(LanState::Connecting, ticket))
        return false;

    auto next = std::make_unique<LAN>();
    if (!next->StartHost(playerName.c_str(), maxPlayers))
        next.reset();
    return finishConnecting(ticket, std::move(next), LanState::Hosting);
}

bool LanSession::join(const std::string& playerName, const std::string& address)
{
    int ticket;
    if (!startConnecting(LanState::Connecting, ticket))
        return false;

    // Outside the lock, as it blocks and nothing else has this object yet
    auto next = std::make_unique<LAN>();
    if (!next->StartClient(playerName.c_str(), address.c_str(), [&] { return connectTicket.load() != ticket; }))
        next.reset();
    return finishConnecting(ticket, std::move(next), LanState::Joined);
}

bool LanSession::startDiscovery()
{
    int ticket;
    if (!startConnecting(LanState::Discovering, ticket))
        return false;

    auto next = std::make_unique<LAN>();
    if (!next->StartDiscovery())
        next.reset();
    return finishConnecting(ticket, std::move(next), LanState::Discovering);
}

void LanSession::stopDiscovery()
{
    std::unique_ptr<LAN> ended;
    std::lock_guard guard(lock);
    if (state.load() == LanState::Discovering)
        ended = takeSession();
}

void LanSession::leave()
{
    stopSession(false);
}

void LanSession::close()
{
    stopSession(true);
}

void LanSession::stopSession(bool isClosing)
{
    // First, so the emulator thread stops taking the lock again and again
    isOn = false;
    std::unique_ptr<LAN> ended;
    {
        std::lock_guard guard(lock);
        ended = takeSession();
        isClosed |= isClosing;
    }
    idleWake.notify_all();
}

std::unique_ptr<LAN> LanSession::takeSession()
{
    std::unique_ptr<LAN> ended = std::move(lan);
    connectTicket++;
    isOn = false;
    setState(LanState::Idle);
    updatePlayers();
    return ended;
}

static bool isSessionOn(LanState state)
{
    return state != LanState::Idle && state != LanState::Lost;
}

void LanSession::setState(LanState next)
{
    LanState last = state.exchange(next);
    if (onChanged && isSessionOn(last) != isSessionOn(next))
        onChanged(isSessionOn(next));
}

bool LanSession::startConnecting(LanState next, int& ticket)
{
    std::unique_ptr<LAN> ended;
    std::lock_guard guard(lock);
    LanState current = state.load();
    if (isClosed || current == LanState::Connecting || current == LanState::Hosting || current == LanState::Joined)
        return false;

    ended = std::move(lan);
    ticket = ++connectTicket;
    setState(next);
    if (!idleThread.joinable())
        idleThread = std::thread([this] { runIdleThread(); });
    return true;
}

bool LanSession::finishConnecting(int ticket, std::unique_ptr<LAN> connected, LanState next)
{
    {
        std::lock_guard guard(lock);
        if (ticket != connectTicket)
            return false;

        setState(connected ? next : LanState::Idle);
        if (!connected)
            return false;

        lan = std::move(connected);
        stats = {};
        frameReceiveTime = std::chrono::nanoseconds(0);
        framesSinceHostFrame = MAX_FRAMES_BETWEEN_HOST_FRAMES;
        hasTakenFrame = false;
        // The game may have turned its wifi on before the session started
        if (isWifiOn && next != LanState::Discovering)
            lan->Begin(INSTANCE);
        updatePlayers();
        isOn = next != LanState::Discovering;
    }
    idleWake.notify_all();
    return true;
}

bool LanSession::isLinked() const
{
    LanState current = getState();
    return current == LanState::Connecting || current == LanState::Hosting || current == LanState::Joined;
}

std::vector<LanPlayer> LanSession::getPlayers()
{
    std::lock_guard guard(playersLock);
    return players;
}

std::vector<LanGame> LanSession::getGames()
{
    std::lock_guard guard(lock);
    std::vector<LanGame> games;
    if (!lan || state.load() != LanState::Discovering)
        return games;

    for (const auto& [address, game] : lan->GetDiscoveryList())
    {
        std::string text = std::to_string(address >> 24) + "." + std::to_string((address >> 16) & 0xFF) + "." +
                           std::to_string((address >> 8) & 0xFF) + "." + std::to_string(address & 0xFF);
        games.push_back({std::move(text), game.SessionName, game.NumPlayers, game.MaxPlayers});
    }
    return games;
}

void LanSession::updatePlayers()
{
    std::vector<LanPlayer> next;
    LanState current = state.load();
    if (lan && (current == LanState::Hosting || current == LanState::Joined))
    {
        bool isHostGone = false;
        for (const LAN::Player& player : lan->GetPlayerList())
        {
            // The core only marks a player this DS lost its connection to
            if (player.Status == LAN::Player_Disconnected)
                isHostGone |= player.ID == 0;
            else
                next.push_back({player.Name, player.Status == LAN::Player_Host, player.IsLocalPlayer, player.Status == LAN::Player_Connecting, player.Ping});
        }
        if (current == LanState::Joined && isHostGone)
        {
            setState(LanState::Lost);
            isOn = false;
            next.clear();
            lan.reset();
        }
    }

    std::lock_guard guard(playersLock);
    players = std::move(next);
}

void LanSession::runIdleThread()
{
    std::unique_lock guard(lock);
    bool isPaused = false;
    while (!isClosed)
    {
        idleWake.wait(guard, [this] { return isClosed || lan; });
        idleWake.wait_for(guard, isPaused && isOn ? PAUSED_INTERVAL : IDLE_INTERVAL, [this] { return isClosed; });
        if (isClosed || !lan)
            continue;

        isPaused = !std::exchange(isEmulatorActive, false);
        if (isPaused)
            lan->ProcessIdle(isWifiOn);
        updatePlayers();
    }
}

void LanSession::setFrameAwaited(std::function<bool()> source)
{
    std::lock_guard guard(lock);
    isFrameAwaited = std::move(source);
}

void LanSession::process()
{
    if (!isOn.load(std::memory_order_relaxed))
        return;

    std::lock_guard guard(lock);
    if (!lan)
        return;

    isEmulatorActive = true;
    stats.frames++;
    stats.maxFrameReceiveTime = std::max(stats.maxFrameReceiveTime, frameReceiveTime.load());
    frameReceiveTime = std::chrono::nanoseconds(0);
    framesSinceHostFrame++;
    // Without wifi the game takes no frames, so they would pile up
    if (isWifiOn)
        lan->Process();
    else
        lan->ProcessIdle(false);
}

void LanSession::begin()
{
    std::lock_guard guard(lock);
    isWifiOn = true;
    if (isOn.load())
        lan->Begin(INSTANCE);
}

void LanSession::end()
{
    std::lock_guard guard(lock);
    bool wasWifiOn = std::exchange(isWifiOn, false);
    if (wasWifiOn && isOn.load())
        lan->End(INSTANCE);
}

bool LanSession::canUseLan()
{
    if (!lan)
        return false;

    isEmulatorActive = true;
    // A loaded state can have the wifi on without begin()
    if (!std::exchange(isWifiOn, true))
        lan->Begin(INSTANCE);
    return true;
}

void LanSession::addReceiveTime(steady_clock::time_point start)
{
    auto time = steady_clock::now() - start;
    stats.receiveTime += time;
    frameReceiveTime = frameReceiveTime.load() + time;
    if (time >= RECEIVE_TIMEOUT)
        stats.receiveTimeouts++;
}

int LanSession::sendPacket(u8* data, int length, u64 timestamp)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    return canUseLan() ? lan->SendPacket(INSTANCE, data, length, timestamp) : 0;
}

int LanSession::receivePacket(u8* data, u64* timestamp)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    if (!canUseLan())
        return 0;

    auto start = steady_clock::now();
    int length = lan->RecvPacket(INSTANCE, data, timestamp);
    addReceiveTime(start);
    hasTakenFrame |= length > 0;
    return length;
}

int LanSession::sendCommand(u8* data, int length, u64 timestamp)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    if (!canUseLan())
        return 0;

    stats.commandsSent++;
    return lan->SendCmd(INSTANCE, data, length, timestamp);
}

int LanSession::sendReply(u8* data, int length, u64 timestamp, u16 aid)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    return canUseLan() ? lan->SendReply(INSTANCE, data, length, timestamp, aid) : 0;
}

int LanSession::sendEarlyReply(u8* data, int length, u64 timestamp, u16 aid, u64 lastCommand)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    return canUseLan() ? lan->SendEarlyReply(INSTANCE, data, length, timestamp, aid, lastCommand) : 0;
}

int LanSession::sendAck(u8* data, int length, u64 timestamp)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    return canUseLan() ? lan->SendAck(INSTANCE, data, length, timestamp) : 0;
}

int LanSession::receiveHostPacket(u8* data, u64* timestamp)
{
    // Tells the core that the DS it follows is gone, or it would wait for it forever
    const int hostGone = -1;
    if (!isOn.load(std::memory_order_relaxed))
        return hostGone;

    std::lock_guard guard(lock);
    // Without a frame from this session, the DS still follows a host of an earlier one
    if (!canUseLan() || !hasTakenFrame)
        return hostGone;

    // A paused host leaves a DS frame waiting 2000 times; without the waits it still takes what has arrived
    bool mustEndFrame = frameReceiveTime.load() > MAX_AWAITED_TIME && isFrameAwaited && isFrameAwaited();
    lan->SetRecvTimeout(mustEndFrame ? 0 : LAN_RECEIVE_TIMEOUT);
    auto start = steady_clock::now();
    int length = lan->RecvHostPacket(INSTANCE, data, timestamp);
    lan->SetRecvTimeout(LAN_RECEIVE_TIMEOUT);
    addReceiveTime(start);
    if (length > 0)
        framesSinceHostFrame = 0;
    return length;
}

u16 LanSession::receiveReplies(u8* data, u64 timestamp, u16 aidMask)
{
    if (!isOn.load(std::memory_order_relaxed))
        return 0;

    std::lock_guard guard(lock);
    if (!canUseLan())
        return 0;

    auto start = steady_clock::now();
    u16 replies = lan->RecvReplies(INSTANCE, data, timestamp, aidMask);
    addReceiveTime(start);
    stats.repliesExpected += std::popcount(aidMask);
    stats.repliesMissed += std::popcount((u16) (aidMask & ~replies));
    return replies;
}

bool LanSession::isPacedByHost() const
{
    return isOn.load(std::memory_order_relaxed) && framesSinceHostFrame < MAX_FRAMES_BETWEEN_HOST_FRAMES;
}

std::chrono::nanoseconds LanSession::getFrameWaitTime() const
{
    return isOn.load(std::memory_order_relaxed) ? frameReceiveTime.load() : std::chrono::nanoseconds(0);
}

LanStats LanSession::takeStats()
{
    std::lock_guard guard(lock);
    return std::exchange(stats, {});
}

}
