// RetroAchievements client on the desktop: one rc_client, worker threads for requests, UI thread owns it.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "Http.h"
#include "achievements/AchievementsLogic.h"
#include "rc_client.h"
#include "retroachievements/ProgressHandler.h"
#include "version.h"

namespace Frontend
{

class Achievements : public MelonDSAndroid::RetroAchievements::ProgressHandler
{
public:
    enum class LoginState { LoggedOut, LoggingIn, LoggedIn, Expired, Failed };

    // The user as the UI shows them; a copy
    struct User
    {
        LoginState State = LoginState::LoggedOut;
        std::string UserName;      // ra_username, also while logged out (expired, failed)
        std::string DisplayName;
        std::string AvatarUrl;
        uint32_t Score = 0;        // hardcore points
        uint32_t SoftcoreScore = 0;
        std::string Message;       // why the last login failed (Failed)
    };

    // The running game's session; a copy
    struct Session
    {
        bool Active = false;       // between BeginSession() and EndSession()
        bool Hardcore = false;     // fixed at its start
        bool Loaded = false;       // rc_client has the game (achievements may still be none)
        uint32_t GameId = 0;
        std::string Title, IconUrl;
    };

    // What Open() is given: the settings and the command line's run-only flags
    struct Config
    {
        bool Disabled = false;               // --no-ra: no client at all this run
        std::string Host;                    // --ra-host: rc_client_set_host (a fake server); empty for retroachievements.org
        std::string UserName;                // ra_username
        std::string Token;                   // desktop_ra_token, already decrypted; empty for none
        std::string RunUserName, RunToken;   // --ra-user and --ra-token: logged in with for the run, never saved
        std::optional<bool> HardcoreRun;     // --ra-hardcore, over ra_hardcore_enabled for every session of the run
        bool RichPresence = true;            // ra_rich_presence
    };

    // What Achievements asks of main; SaveToken and ClearToken always run on the UI thread (posted there when a worker asks)
    struct Hooks
    {
        // runs [task] on the UI thread at its next turn (DesktopEventMessenger::Post); any thread
        std::function<void(std::function<void()>)> PostToUi;
        // Runs [task] on the emulator thread between frames while a session is active; any thread.
        std::function<void(std::function<void()>)> PostToEmulator;
        // a password login's user name and token, to keep (ra_username, and desktop_ra_token through Secret.h)
        std::function<void(const std::string& userName, const std::string& token)> SaveToken;
        // the saved token isn't any good any more (expired, or a logout); the user name stays
        std::function<void()> ClearToken;
    };

    // The user agent's product, followed by rc_client's clause (rc_client_get_user_agent_clause)
    static constexpr const char* USER_AGENT_PRODUCT = "melonadeDS-desktop/" MELONADE_VERSION_NAME;

    Achievements() = default;
    ~Achievements() override;
    Achievements(const Achievements&) = delete;
    Achievements& operator=(const Achievements&) = delete;

    // The client and its workers, and the token login when there's a token (the run's, else the saved one); nothing with Disabled
    void Open(const Config& config, Hooks hooks);
    // Waits briefly for requests in flight, cancels the rest, stops workers and destroys the client.
    void Close();
    bool IsEnabled() const { return Client_ != nullptr; }

    // nothing while logged in or logging in (the settings offer Log out then)
    void LoginWithPassword(const std::string& userName, const std::string& password);
    void Logout();
    User GetUser() const;

    // ra_rich_presence, for the pings from now on; any thread
    void SetRichPresence(bool enabled) { RichPresence = enabled; }

    // Starts the session for [raHash]; hardcore when [hardcoreSetting] and the user is logged in.
    void BeginSession(const std::string& raHash, bool hardcoreSetting);
    // Whether BeginSession() now would be hardcore, by the same rule; any thread.
    bool WouldStartHardcore(bool hardcoreSetting) const;
    // True while the session is hardcore and the login has not failed, expired or logged out; any thread.
    bool IsHardcoreSession() const;
    // --ra-hardcore, when the run has it (over ra_hardcore_enabled)
    std::optional<bool> HardcoreRunOverride() const { return HardcoreRun; }
    // After the emulator thread stopped (no DoFrame() can run): the game unloaded
    void EndSession();
    Session GetSession() const;
    // an unlock or a score that couldn't be sent yet waits (between rc_client's disconnected and reconnected events); any thread
    bool HasPendingUnlocks() const { return PendingUnlocks.load(); }

    // Emulator thread: runs after frame [frame] or while parked, with the console memory view.
    void DoFrame(const ConsoleMemoryView& memory, uint32_t frame);
    void Idle(const ConsoleMemoryView& memory);

    // ProgressHandler, for EmulatorCore::setAchievementsProgressHandler: a state's RCHV section is rc_client's progress; emulator thread
    size_t ProgressSize() override;
    bool SerializeProgress(uint8_t* buffer, size_t size) override;
    bool DeserializeProgress(const uint8_t* buffer, size_t size) override;
    void ResetProgress() override;

    // UI thread: the events queued since the last call, oldest first, in [out] (cleared first; its buffer is reused for the next ones)
    void DrainEvents(std::vector<AchievementEvent>& out);

    rc_client_t* Client() const { return Client_; }
    // Holds off every unload or replace of the game until released; UI thread only, not around Logout() or sessions.
    std::unique_lock<std::mutex> HoldGame() { return std::unique_lock(CallbackLock); }

private:
    struct Job
    {
        std::string Url, Body, ContentType, Api;
        rc_client_server_callback_t Callback = nullptr;
        void* CallbackData = nullptr;
    };

    static void ServerCall(const rc_api_request_t* request, rc_client_server_callback_t callback, void* callbackData, rc_client_t* client);
    static uint32_t ReadMemory(uint32_t address, uint8_t* buffer, uint32_t numBytes, rc_client_t* client);
    static void HandleEvent(const rc_client_event_t* event, rc_client_t* client);
    static void LogMessage(const char* message, const rc_client_t* client);
    static void OnPasswordLogin(int result, const char* error, rc_client_t* client, void* userdata);
    static void OnTokenLogin(int result, const char* error, rc_client_t* client, void* userdata);
    static void OnGameLoaded(int result, const char* error, rc_client_t* client, void* userdata);

    void Enqueue(Job job);
    void WorkerLoop();
    // [job]'s callback with [response]; one at a time (CallbackLock), so the copies after it see what it changed
    void Finish(const Job& job, const Http::Response& response);
    // a login's end: the user, the event, the token kept or cleared, and a session that waits for a login loaded
    void FinishLogin(int result, const char* error, bool withToken);
    // the session isn't hardcore any more (a logout, a login that failed or expired)
    void DropSessionHardcore();
    // before a login: one that nobody is signed in for can't bring a session's hardcore back
    void DropHardcoreIfSignedOut();
    void Push(AchievementEvent event);
    // [memory] and this thread as the one rc_client may read through, around a call into it
    void BeginMemoryAccess(const ConsoleMemoryView& memory);
    void EndMemoryAccess();

    rc_client_t* Client_ = nullptr;
    Hooks Hook;
    // set at Open(), then read only
    std::optional<bool> HardcoreRun;

    // the workers' queue (guarded by QueueLock) and their HTTP client; Stopping makes the workers answer every job with an error
    std::unique_ptr<Http::Client> Http_;
    std::mutex QueueLock;
    std::condition_variable QueueWake;
    std::deque<Job> Queue;
    int InFlight = 0;
    bool Stopping = false;
    std::vector<std::thread> Workers;
    // Serializes worker calls into rc_client with all game unloads and loads; taken before other locks.
    std::mutex CallbackLock;

    // UserLock guards UserInfo; SessionLock guards SessionInfo and orders a login's load against EndSession().
    mutable std::mutex UserLock;
    User UserInfo;
    // logged in with --ra-token: its token is never saved, and a logout or its expiry leaves the saved one alone; under UserLock
    bool RunTokenLogin = false;
    mutable std::mutex SessionLock;
    Session SessionInfo;
    std::string SessionHash;
    bool SessionLoadStarted = false;
    // counted up by each BeginSession, so a task made for one session can tell (IsSameSession) when it runs in another
    uint32_t SessionNumber = 0;

    std::atomic_bool RichPresence = true;
    // the session's hardcore, for the ping shim on the workers
    std::atomic_bool SessionHardcore = false;
    std::atomic_bool PendingUnlocks = false;
    // the last frame the emulator thread ran, for the events
    std::atomic<uint32_t> LastFrame = 0;

    // The thread rc_client may read memory on, and its view, which only that thread touches.
    std::atomic<std::thread::id> MemoryThread;
    ConsoleMemoryView Memory;

    // the events for the UI thread, guarded by EventLock; capped, so a UI that doesn't drain can't grow it for ever
    std::mutex EventLock;
    std::vector<AchievementEvent> Events;
    uint32_t DroppedEvents = 0;
};

}
