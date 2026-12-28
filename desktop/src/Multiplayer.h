// The running DS game's multiplayer session as the menus use it: hosting, joining off the UI thread, and the search for games; UI thread only.
#pragma once

#include <future>
#include <memory>
#include <string>

namespace MelonDSAndroid { class LanSession; }

namespace Frontend
{

// the players a hosted session takes, the most the core supports
constexpr int MAX_MULTIPLAYER_PLAYERS = 16;

// an IPv4 address without the blanks around it, or "" when [text] is something else
std::string ReadIpAddress(const std::string& text);
// this computer's IPv4 address in its network, "" without one
std::string OwnIpAddress();

class Multiplayer
{
public:
    enum class Problem { None, HostFailed, JoinFailed, Lost };

    // ends a join that still runs
    ~Multiplayer();

    // Each pass: the running DS game's session, or null. Returns what to tell the player while the page isn't open, "" for nothing.
    std::string Update(const std::shared_ptr<MelonDSAndroid::LanSession>& current);
    // null without a DS game
    MelonDSAndroid::LanSession* GetSession() const { return Session.get(); }

    void Host(const std::string& playerName);
    // returns at once; IsConnecting() until it's done
    void Join(const std::string& playerName, const std::string& address);
    // ends the session or a join
    void Leave();
    bool IsConnecting() const { return Joining.valid() && !IsCancelled; }
    const std::string& JoinAddress() const { return Address; }

    // games are only searched for while the page is open
    void SetPageOpen(bool isOpen);
    // false when the search couldn't start
    bool CanSearch() const { return !HasSearchFailed; }
    // why the last session ended or didn't start, until the next one or the page closes
    Problem LastProblem() const { return Last; }

private:
    std::string TakeJoinResult();

    std::shared_ptr<MelonDSAndroid::LanSession> Session;
    // the join's result, and the session it's for
    std::future<bool> Joining;
    std::shared_ptr<MelonDSAndroid::LanSession> JoinSession;
    std::string Address;
    // the player or the game's end cancelled the join, whose result is still to come
    bool IsCancelled = false;
    bool IsPageOpen = false;
    bool HasSearchFailed = false;
    Problem Last = Problem::None;
};

}
