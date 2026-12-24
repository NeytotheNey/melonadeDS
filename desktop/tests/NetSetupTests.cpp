// The DS's Wi-Fi without the internet: Slirp itself answers ARP and DHCP; and a driver that hangs, as a name lookup can
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "NetSetup.h"
#include "Test.h"

using namespace Frontend;
using namespace melonDS;

namespace
{

using Bytes = std::vector<u8>;
using Clock = std::chrono::steady_clock;

const Bytes DS_MAC = {0x00, 0x09, 0xBF, 0x11, 0x22, 0x33};

void Append(Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); }

// the next packet the DS gets, within two seconds
Bytes Receive(Net& net)
{
    auto end = Clock::now() + std::chrono::seconds(2);
    u8 data[2048];
    while (Clock::now() < end)
    {
        if (int len = net.RecvPacket(data, 0))
            return Bytes(data, data + len);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return {};
}

// who has 10.64.0.1 (Slirp's own address)?
Bytes ArpRequest()
{
    Bytes packet(6, 0xFF);
    Append(packet, DS_MAC);
    Append(packet, {0x08, 0x06, 0, 1, 0x08, 0, 6, 4, 0, 1});
    Append(packet, DS_MAC);
    Append(packet, {10, 64, 0, 16, 0, 0, 0, 0, 0, 0, 10, 64, 0, 1});
    packet.resize(60);
    return packet;
}

Bytes DhcpDiscover()
{
    Bytes bootp = {1, 1, 6, 0, 0x12, 0x34, 0x56, 0x78};
    bootp.resize(28);
    Append(bootp, DS_MAC);
    bootp.resize(236);
    Append(bootp, {0x63, 0x82, 0x53, 0x63, 53, 1, 1, 255});
    bootp.resize(300);
    Bytes packet(6, 0xFF);
    Append(packet, DS_MAC);
    Append(packet, {0x08, 0x00});
    int udpLength = 8 + (int)bootp.size(), ipLength = 20 + udpLength;
    Bytes ip = {0x45, 0, (u8)(ipLength >> 8), (u8)ipLength, 0, 1, 0, 0, 64, 17, 0, 0, 0, 0, 0, 0, 255, 255, 255, 255};
    u32 sum = 0;
    for (size_t i = 0; i < ip.size(); i += 2)
        sum += (ip[i] << 8) | ip[i + 1];
    sum = ~((sum & 0xFFFF) + (sum >> 16));
    ip[10] = (u8)(sum >> 8);
    ip[11] = (u8)sum;
    Append(packet, ip);
    Append(packet, {0, 68, 0, 67, (u8)(udpLength >> 8), (u8)udpLength, 0, 0});
    Append(packet, bootp);
    return packet;
}

struct HangingDriver : NetDriver
{
    explicit HangingDriver(std::shared_ptr<std::atomic_bool> letGo) : LetGo(std::move(letGo)) {}
    int SendPacket(u8*, int len) noexcept override
    {
        while (!*LetGo)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return len;
    }
    void RecvCheck() noexcept override {}
    std::shared_ptr<std::atomic_bool> LetGo;
};

}

TEST(NetSetup, theRouterAnswersArp)
{
    auto net = MakeNet(true);
    net->RegisterInstance(0);
    Bytes request = ArpRequest();
    CHECK_EQ(60, net->SendPacket(request.data(), (int)request.size(), 0));
    Bytes reply = Receive(*net);
    CHECK(reply.size() >= 42);
    if (reply.size() < 42)
        return;
    CHECK(std::equal(DS_MAC.begin(), DS_MAC.end(), reply.begin()));
    CHECK(reply[12] == 0x08 && reply[13] == 0x06 && reply[21] == 2);
    CHECK(reply[28] == 10 && reply[29] == 64 && reply[30] == 0 && reply[31] == 1);
}

TEST(NetSetup, dhcpOffersAnAddress)
{
    auto net = MakeNet(true);
    net->RegisterInstance(0);
    Bytes request = DhcpDiscover();
    net->SendPacket(request.data(), (int)request.size(), 0);
    Bytes offer = Receive(*net);
    CHECK(offer.size() > 62);
    if (offer.size() <= 62)
        return;
    // BOOTP's reply with the DS's address
    CHECK_EQ(2, (int)offer[42]);
    CHECK(offer[58] == 10 && offer[59] == 64 && offer[60] == 0 && offer[61] == 16);
}

TEST(NetSetup, withoutADriverNothingComesBack)
{
    auto net = MakeNet(false);
    net->RegisterInstance(0);
    Bytes request = ArpRequest();
    u8 data[2048];
    CHECK_EQ(0, net->SendPacket(request.data(), (int)request.size(), 0));
    CHECK_EQ(0, net->RecvPacket(data, 0));
    CHECK(net->GetDriver() == nullptr);
}

TEST(NetSetup, aHangingLookupHoldsUpNeitherTheGameNorItsStop)
{
    auto letGo = std::make_shared<std::atomic_bool>(false);
    auto net = MakeNetWith([letGo](const Platform::SendPacketCallback&) { return std::make_unique<HangingDriver>(letGo); });
    net->RegisterInstance(0);
    Bytes request = ArpRequest();
    u8 data[2048];
    auto start = Clock::now();
    for (int i = 0; i < 1000; i++)
    {
        net->SendPacket(request.data(), (int)request.size(), 0);
        CHECK_EQ(0, net->RecvPacket(data, 0));
    }
    CHECK(Clock::now() - start < std::chrono::milliseconds(200));
    start = Clock::now();
    net.reset();
    CHECK(Clock::now() - start < std::chrono::seconds(1));
    *letGo = true;
}
