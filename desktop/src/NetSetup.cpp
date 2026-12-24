#include "NetSetup.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#ifndef _WIN32
#include <csignal>
#endif
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "net/Net_Slirp.h"

using namespace melonDS;

namespace Frontend
{

namespace
{

// what the DS can send while a lookup holds the thread up; the rest is lost, as on a bad connection
constexpr size_t MAX_WAITING_PACKETS = 256;
// the core's packet buffer, whose places Slirp's driver reads whatever a packet's length is
constexpr int MAX_PACKET_BYTES = 2048;
// a stopping game waits this long for the thread, which is then left to end by itself
constexpr std::chrono::milliseconds MAX_STOP_WAIT(300);

struct Packet
{
    int Length = 0;
    std::vector<u8> Bytes = std::vector<u8>(MAX_PACKET_BYTES);
};

// Slirp sends without MSG_NOSIGNAL: a server that hung up would end the app. Only for this thread, as children inherit an ignored signal.
void BlockBrokenPipeSignal()
{
#ifndef _WIN32
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &signals, nullptr); // it can't fail with these arguments
#endif
}

class ThreadedNetDriver : public NetDriver
{
public:
    ThreadedNetDriver(Net& net, NetDriverFactory makeDriver) : MakeDriver(std::move(makeDriver)) { Shared->Target = &net; }

    ~ThreadedNetDriver() override
    {
        {
            std::lock_guard guard(Shared->TargetLock);
            Shared->Target = nullptr;
        }
        if (!Worker.joinable())
            return;
        std::unique_lock lock(Shared->Lock);
        Shared->IsStopping = true;
        Shared->Wake.notify_all();
        bool hasEnded = Shared->Wake.wait_for(lock, MAX_STOP_WAIT, [this] { return Shared->HasEnded; });
        lock.unlock();
        if (hasEnded)
            Worker.join();
        else
        {
            printf("Wi-Fi: a name lookup is still waiting for its answer, so it's left behind\n");
            Worker.detach();
        }
    }

    int SendPacket(u8* data, int len) noexcept override
    {
        if (len <= 0 || len > MAX_PACKET_BYTES)
            return 0;
        std::lock_guard guard(Shared->Lock);
        if (Shared->Packets.size() < MAX_WAITING_PACKETS)
        {
            Packet& packet = Shared->Packets.emplace_back();
            packet.Length = len;
            std::copy_n(data, len, packet.Bytes.begin());
        }
        WakeWorker();
        return len;
    }

    // what came in is there at the next call, as the DS asks again all the time
    void RecvCheck() noexcept override
    {
        std::lock_guard guard(Shared->Lock);
        Shared->WantsCheck = true;
        WakeWorker();
    }

private:
    // outlives this driver while the thread is left behind
    struct State
    {
        std::mutex Lock;
        std::condition_variable Wake;
        std::vector<Packet> Packets;
        bool WantsCheck = false;
        bool IsStopping = false;
        bool HasEnded = false;
        // apart from Lock, as the driver calls back in the middle of its work
        std::mutex TargetLock;
        Net* Target = nullptr;
    };

    // under Shared->Lock
    void WakeWorker()
    {
        if (!Worker.joinable())
            Worker = std::thread(Run, Shared, MakeDriver);
        Shared->Wake.notify_all();
    }

    static void Run(std::shared_ptr<State> shared, NetDriverFactory makeDriver)
    {
        BlockBrokenPipeSignal();
        printf("Wi-Fi: the DS is on the network\n");
        {
            std::unique_ptr<NetDriver> driver = makeDriver([shared](const u8* data, int len)
            {
                std::lock_guard guard(shared->TargetLock);
                if (shared->Target)
                    shared->Target->RXEnqueue(data, len);
            });
            while (driver && RunOnce(*shared, *driver)) {}
        }
        std::lock_guard guard(shared->Lock);
        shared->HasEnded = true;
        shared->Wake.notify_all();
    }

    // false once the game stopped
    static bool RunOnce(State& shared, NetDriver& driver)
    {
        std::vector<Packet> packets;
        bool wantsCheck;
        {
            std::unique_lock lock(shared.Lock);
            shared.Wake.wait(lock, [&] { return shared.IsStopping || shared.WantsCheck || !shared.Packets.empty(); });
            if (shared.IsStopping)
                return false;
            packets.swap(shared.Packets);
            wantsCheck = std::exchange(shared.WantsCheck, false);
        }
        for (Packet& packet : packets)
        {
            {
                std::lock_guard guard(shared.Lock);
                if (shared.IsStopping)
                    return false;
            }
            driver.SendPacket(packet.Bytes.data(), packet.Length);
        }
        if (wantsCheck)
            driver.RecvCheck();
        return true;
    }

    NetDriverFactory MakeDriver;
    std::shared_ptr<State> Shared = std::make_shared<State>();
    std::thread Worker;
};

}

std::shared_ptr<Net> MakeNet(bool isConnected)
{
    if (!isConnected)
        return std::make_shared<Net>();
    return MakeNetWith([](const Platform::SendPacketCallback& receive) { return std::make_unique<Net_Slirp>(receive); });
}

void DisconnectNet(Net& net)
{
    net.SetDriver(nullptr);
}

std::shared_ptr<Net> MakeNetWith(NetDriverFactory makeDriver)
{
    auto net = std::make_shared<Net>();
    net->SetDriver(std::make_unique<ThreadedNetDriver>(*net, std::move(makeDriver)));
    return net;
}

}
