// The menus' side of a multiplayer session, with a real host over 127.0.0.1
#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include <enet/enet.h>

#include "LanSession.h"
#include "Multiplayer.h"
#include "Test.h"

using Frontend::Multiplayer;
using Frontend::ReadIpAddress;
using MelonDSAndroid::LanSession;
using MelonDSAndroid::LanState;

namespace
{

const std::string LOCALHOST = "127.0.0.1";

// Passes of the main loop until [isDone]; the last thing Update had to tell in [notice]
bool RunUntil(Multiplayer& multiplayer, const std::shared_ptr<LanSession>& session, std::string& notice, const std::function<bool()>& isDone)
{
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (std::chrono::steady_clock::now() < end)
    {
        if (std::string text = multiplayer.Update(session); !text.empty())
            notice = text;
        if (isDone())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

}

TEST(Multiplayer, readsIpAddresses)
{
    CHECK(ReadIpAddress(" 192.168.1.20 ") == "192.168.1.20");
    CHECK(ReadIpAddress("10.0.0.1") == "10.0.0.1");
    for (const char* text : {"", "  ", "192.168.1", "192.168.1.256", "192.168.1.2.3", "example.com", "192.168.1.20:7064", "::1"})
        CHECK(ReadIpAddress(text).empty());
}

TEST(Multiplayer, joinsOffTheThreadAndNoticesALostHost)
{
    LanSession host;
    if (!host.host("Host", 2))
    {
        std::printf("skipped: the port is in use\n");
        return;
    }
    auto session = std::make_shared<LanSession>();
    Multiplayer multiplayer;
    std::string notice;
    multiplayer.Update(session);
    multiplayer.Join("Guest", LOCALHOST);
    CHECK(multiplayer.IsConnecting());
    CHECK(RunUntil(multiplayer, session, notice, [&] { return !multiplayer.IsConnecting(); }));
    CHECK(session->getState() == LanState::Joined);
    CHECK(!notice.empty());

    notice.clear();
    host.leave();
    CHECK(RunUntil(multiplayer, session, notice, [&] { return multiplayer.LastProblem() == Multiplayer::Problem::Lost; }));
    CHECK(!notice.empty());
    CHECK(session->getState() == LanState::Idle);
}

// The host never answers. A cancelled join tells nothing, and neither the next game nor the app's end waits for it.
TEST(Multiplayer, cancelledJoinEndsSoonAndSilently)
{
    enet_initialize();
    ENetAddress address {ENET_HOST_ANY, 7064};
    ENetHost* silent = enet_host_create(&address, 1, 2, 0, 0);
    auto start = std::chrono::steady_clock::now();
    auto session = std::make_shared<LanSession>(), next = std::make_shared<LanSession>();
    std::string notice;
    {
        Multiplayer multiplayer;
        multiplayer.Update(session);
        multiplayer.Join("Guest", LOCALHOST);
        multiplayer.Leave();
        CHECK(!multiplayer.IsConnecting());
        multiplayer.Join("Guest", LOCALHOST);
        for (int i = 0; i < 100; i++)
        {
            CHECK(multiplayer.Update(session).empty());
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(multiplayer.LastProblem() == Multiplayer::Problem::None);

        multiplayer.Join("Guest", LOCALHOST);
        session->close();
        CHECK(multiplayer.Update(next).empty());
        multiplayer.SetPageOpen(true);
        CHECK(RunUntil(multiplayer, next, notice, [&] { return next->getState() == LanState::Discovering || !multiplayer.CanSearch(); }));
        multiplayer.Join("Guest", LOCALHOST);
    }
    CHECK(next->getState() == LanState::Idle);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(4));
    if (silent)
        enet_host_destroy(silent);
    enet_deinitialize();
}

TEST(Multiplayer, failedJoinIsAProblemUntilThePageCloses)
{
    auto session = std::make_shared<LanSession>();
    Multiplayer multiplayer;
    std::string notice;
    multiplayer.Update(session);
    multiplayer.SetPageOpen(true);
    multiplayer.Join("Guest", LOCALHOST);
    CHECK(RunUntil(multiplayer, session, notice, [&] { return multiplayer.LastProblem() == Multiplayer::Problem::JoinFailed; }));
    CHECK(notice.empty());
    multiplayer.SetPageOpen(false);
    CHECK(multiplayer.LastProblem() == Multiplayer::Problem::None);
    CHECK(RunUntil(multiplayer, session, notice, [&] { return session->getState() == LanState::Idle; }));
}
