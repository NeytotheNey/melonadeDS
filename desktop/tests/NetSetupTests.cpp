// The DS's Wi-Fi without the internet: Slirp itself answers ARP and DHCP; and a driver that hangs, as a name lookup can
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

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

// a game online: each packet the DS sends brings back a flood of 5 ms
struct FloodDriver : NetDriver
{
    explicit FloodDriver(Platform::SendPacketCallback receive) : Receive(std::move(receive)) {}
    int SendPacket(u8* data, int len) noexcept override
    {
        for (auto end = Clock::now() + std::chrono::milliseconds(5); Clock::now() < end;)
            Receive(data, len);
        return len;
    }
    void RecvCheck() noexcept override {}
    Platform::SendPacketCallback Receive;
};

// what Slirp's driver may read past a short packet's end
struct CheckingDriver : NetDriver
{
    explicit CheckingDriver(std::shared_ptr<std::atomic<int>> result) : Result(std::move(result)) {}
    int SendPacket(u8* data, int len) noexcept override
    {
        *Result = std::all_of(data + len, data + 2048, [](u8 b) { return b == 0; }) ? 1 : 2;
        return len;
    }
    void RecvCheck() noexcept override {}
    std::shared_ptr<std::atomic<int>> Result;
};

#ifndef _WIN32
// the DS's side of a TCP connection to this computer, which Slirp has at 10.64.0.1
class TcpClient
{
public:
    TcpClient(Net& net, u16 port) : Network(net), Port(port) {}

    bool Connect()
    {
        Send(SYN, {});
        Bytes answer = ReceiveTcp(SYN | ACK);
        if (answer.empty())
            return false;
        Seq++;
        Ack = Read32(answer, 38) + 1;
        Send(ACK, {});
        return true;
    }
    void SendData(const Bytes& data)
    {
        Send(ACK | PSH, data);
        Seq += (u32)data.size();
    }
    // the next TCP packet with these flags; empty after two seconds
    Bytes ReceiveTcp(u8 flags)
    {
        for (;;)
        {
            Bytes packet = Receive(Network);
            if (packet.empty() || (packet.size() >= 54 && packet[23] == 6 && (packet[47] & flags) == flags))
                return packet;
        }
    }

    static constexpr u8 FIN = 1, SYN = 2, PSH = 8, ACK = 16;

private:
    static u32 Read32(const Bytes& from, size_t at) { return from[at] << 24 | from[at + 1] << 16 | from[at + 2] << 8 | from[at + 3]; }
    static void Add32(Bytes& to, u32 value) { Append(to, {(u8)(value >> 24), (u8)(value >> 16), (u8)(value >> 8), (u8)value}); }
    static void SetSum(Bytes& in, size_t from, size_t at, u32 sum)
    {
        for (size_t i = from; i < in.size(); i++)
            sum += (i - from) % 2 ? in[i] : in[i] << 8;
        while (sum >> 16)
            sum = (sum & 0xFFFF) + (sum >> 16);
        in[at] = (u8)(~sum >> 8);
        in[at + 1] = (u8)~sum;
    }

    void Send(u8 flags, const Bytes& data)
    {
        int tcpLength = 20 + (int)data.size(), ipLength = 20 + tcpLength;
        Bytes packet = {0x52, 0x55, 10, 64, 0, 1};
        Append(packet, DS_MAC);
        Append(packet, {0x08, 0x00, 0x45, 0, (u8)(ipLength >> 8), (u8)ipLength, 0, 1, 0, 0, 64, 6, 0, 0, 10, 64, 0, 16, 10, 64, 0, 1});
        SetSum(packet, 14, 24, 0);
        Append(packet, {0x40, 0, (u8)(Port >> 8), (u8)Port});
        Add32(packet, Seq);
        Add32(packet, Ack);
        Append(packet, {0x50, flags, 0x20, 0, 0, 0, 0, 0});
        Append(packet, data);
        // with the addresses, the protocol and the length
        SetSum(packet, 34, 50, 2 * (10 << 8 | 64) + 16 + 1 + 6 + tcpLength);
        Network.SendPacket(packet.data(), (int)packet.size(), 0);
    }

    Net& Network;
    u16 Port;
    u32 Seq = 1000, Ack = 0;
};
#endif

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

TEST(NetSetup, shortPacketsComeWithZerosAfterThem)
{
    auto result = std::make_shared<std::atomic<int>>(0);
    auto net = MakeNetWith([result](const Platform::SendPacketCallback&) { return std::make_unique<CheckingDriver>(result); });
    Bytes request = ArpRequest();
    request.resize(14);
    net->SendPacket(request.data(), (int)request.size(), 0);
    auto end = Clock::now() + std::chrono::seconds(2);
    while (*result == 0 && Clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK_EQ(1, result->load());
}

// the order GameSession ends a game in; run under ThreadSanitizer too when this code changes
TEST(NetSetup, aFloodOfPacketsMeetsGamesThatStartAndStop)
{
    Bytes request = ArpRequest();
    u8 data[2048];
    for (int game = 0; game < 40; game++)
    {
        auto net = MakeNetWith([](const Platform::SendPacketCallback& receive) { return std::make_unique<FloodDriver>(receive); });
        net->RegisterInstance(0);
        net->SendPacket(request.data(), (int)request.size(), 0);
        // stopped in the middle of the flood
        CHECK(!Receive(*net).empty());
        for (int i = 0; i < game; i++)
            net->RecvPacket(data, 0);
        DisconnectNet(*net);
        net->UnregisterInstance(0);
        CHECK_EQ(0, net->SendPacket(request.data(), (int)request.size(), 0));
    }
}

#ifndef _WIN32
// without the thread's blocked SIGPIPE this ends the whole test program
TEST(NetSetup, aServerThatHangsUpEndsOnlyItsConnection)
{
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    CHECK(bind(listener, (sockaddr*)&address, size) == 0 && listen(listener, 1) == 0 && getsockname(listener, (sockaddr*)&address, &size) == 0);

    auto net = MakeNet(true);
    net->RegisterInstance(0);
    // Slirp learns the DS's address from it
    Bytes arp = ArpRequest();
    net->SendPacket(arp.data(), (int)arp.size(), 0);
    Receive(*net);
    TcpClient client(*net, ntohs(address.sin_port));
    CHECK(client.Connect());
    int server = accept(listener, nullptr, nullptr);
    CHECK(server >= 0);
    client.SendData({'h', 'i'});
    char text[2] = {};
    CHECK(recv(server, text, 2, MSG_WAITALL) == 2 && text[0] == 'h' && text[1] == 'i');
    close(server);
    CHECK(!client.ReceiveTcp(TcpClient::FIN).empty());
    for (int i = 0; i < 5; i++)
    {
        client.SendData({'m', 'o', 'r', 'e'});
        Receive(*net);
    }
    // and the network goes on
    while (!Receive(*net).empty()) {}
    net->SendPacket(arp.data(), (int)arp.size(), 0);
    CHECK(!Receive(*net).empty());
    close(listener);
}
#endif
