#include "Multiplayer.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <chrono>

#include "LanSession.h"

using MelonDSAndroid::LanSession;
using MelonDSAndroid::LanState;

namespace Frontend
{

std::string ReadIpAddress(const std::string& text)
{
    constexpr const char* BLANKS = " \t\r\n";
    size_t start = text.find_first_not_of(BLANKS);
    if (start == std::string::npos)
        return "";
    std::string address = text.substr(start, text.find_last_not_of(BLANKS) - start + 1);
    in_addr parsed;
    return inet_pton(AF_INET, address.c_str(), &parsed) == 1 ? address : "";
}

std::string OwnIpAddress()
{
    auto handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (handle == INVALID_SOCKET)
        return "";
#else
    if (handle < 0)
        return "";
#endif
    // a UDP connect sends nothing: it only picks the network card the way out goes through (192.0.2.1 is an address for examples)
    sockaddr_in outside {};
    outside.sin_family = AF_INET;
    outside.sin_port = htons(9);
    inet_pton(AF_INET, "192.0.2.1", &outside.sin_addr);
    sockaddr_in own {};
    socklen_t size = sizeof(own);
    char text[INET_ADDRSTRLEN] = "";
    if (connect(handle, (const sockaddr*)&outside, sizeof(outside)) == 0 && getsockname(handle, (sockaddr*)&own, &size) == 0)
        inet_ntop(AF_INET, &own.sin_addr, text, sizeof(text));
#ifdef _WIN32
    closesocket(handle);
#else
    close(handle);
#endif
    return text;
}

Multiplayer::~Multiplayer()
{
    // again and again, as a join that hasn't begun yet can't be cancelled
    while (Joining.valid() && Joining.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready)
        JoinSession->leave();
}

std::string Multiplayer::Update(const std::shared_ptr<LanSession>& current)
{
    if (current != Session)
    {
        // a game's end closed the old one
        IsCancelled = true;
        HasSearchFailed = false;
        Last = Problem::None;
        Session = current;
    }
    std::string notice = TakeJoinResult();
    if (Session && Session->getState() == LanState::Lost)
    {
        Session->leave();
        Last = Problem::Lost;
        notice = "Multiplayer: the connection to the host was lost";
    }
    if (Session && IsPageOpen && !Joining.valid() && !HasSearchFailed && Session->getState() == LanState::Idle)
        HasSearchFailed = !Session->startDiscovery();
    return IsPageOpen ? "" : notice;
}

std::string Multiplayer::TakeJoinResult()
{
    if (!Joining.valid())
        return "";
    if (Joining.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        if (IsCancelled)
            JoinSession->leave();
        return "";
    }
    bool hasJoined = Joining.get();
    JoinSession.reset();
    if (IsCancelled)
        return "";
    if (!hasJoined)
        Last = Problem::JoinFailed;
    return hasJoined ? "Multiplayer: joined the game" : "Multiplayer: couldn't join the game";
}

void Multiplayer::Host(const std::string& playerName)
{
    if (!Session || Joining.valid())
        return;
    Last = Session->host(playerName, MAX_MULTIPLAYER_PLAYERS) ? Problem::None : Problem::HostFailed;
}

void Multiplayer::Join(const std::string& playerName, const std::string& address)
{
    if (!Session || Joining.valid())
        return;
    Last = Problem::None;
    HasSearchFailed = false;
    IsCancelled = false;
    Address = address;
    JoinSession = Session;
    Joining = std::async(std::launch::async, [session = Session, playerName, address] { return session->join(playerName, address); });
}

void Multiplayer::Leave()
{
    IsCancelled = Joining.valid();
    if (Session)
        Session->leave();
}

void Multiplayer::SetPageOpen(bool isOpen)
{
    IsPageOpen = isOpen;
    HasSearchFailed = false;
    if (isOpen)
        return;
    Last = Problem::None;
    // (a join that's about to begin replaces the search itself)
    if (Session && !Joining.valid())
        Session->stopDiscovery();
}

}
