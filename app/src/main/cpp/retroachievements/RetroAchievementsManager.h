#ifndef RETROACHIEVEMENTSMANAGER_H
#define RETROACHIEVEMENTSMANAGER_H

#include <cstddef>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "MelonEventMessenger.h"
#include "ProgressHandler.h"
#include "RAAchievement.h"
#include "RALeaderboard.h"
#include "rcheevos.h"
#include "Savestate.h"
#include "types.h"

namespace MelonDSAndroid
{
namespace RetroAchievements
{

class RetroAchievementsManager
{
public:
    /** Reads [numBytes] (0, 1, 2 or 4) at an rcheevos [address] into [value], little endian; false for an address outside the console's map. */
    using MemoryPeek = bool (*)(void* context, unsigned address, unsigned numBytes, unsigned& value);

    /** [context] goes to every [peek] call and must outlive the manager. */
    RetroAchievementsManager(MemoryPeek peek, void* context);
    ~RetroAchievementsManager();
    bool LoadAchievements(std::list<RAAchievement> achievements);
    bool LoadLeaderboards(std::list<RALeaderboard> leaderboards);
    void UnloadEverything();
    /** Whether achievements, leaderboards or a rich presence script are loaded, or the progress handler has a game. */
    bool IsSetLoaded();
    void SetupRichPresence(std::string richPresenceScript);
    std::string GetRichPresenceStatus();
    /** Writes the rich presence text into [buffer]; false, with the text empty, when no script is set. */
    bool FormatRichPresence(char* buffer, size_t size);
    std::vector<RARuntimeAchievement> GetRuntimeAchievements();
    bool DoSavestate(melonDS::Savestate* savestate);
    /** The bytes SerializeProgress() writes for the loaded set now, 0 if the runtime cannot be serialized. */
    size_t GetProgressSize();
    /** Writes the progress into [buffer]; returns its length, or 0 if it does not fit [size], cannot be serialized or the handler has none. */
    size_t SerializeProgress(melonDS::u8* buffer, size_t size);
    /** Loads progress SerializeProgress() wrote; empty or refused bytes reset the runtime (or the handler's progress) and give false. */
    bool LoadProgress(const melonDS::u8* data, size_t size);
    void Reset();
    void FrameUpdate();
    /** [handler] (null for none) owns the progress in states; it must outlive the manager or be cleared first; emulator thread. */
    void SetProgressHandler(ProgressHandler* handler);

    static void CheevosEventHandler(const rc_runtime_event_t* runtime_event);

    static std::weak_ptr<MelonEventMessenger> EventMessenger;

private:

    static std::string GetLeaderboardFormattedValue(int leaderboardId, int value);
    static unsigned PeekMemory(unsigned address, unsigned numBytes, void* ud);
    void FlushPeekWarnings();
    // DoSavestate()'s RCHV section with the progress handler, the lock held
    bool SaveHandlerProgress(melonDS::Savestate* savestate);
    bool LoadHandlerProgress(melonDS::Savestate* savestate);

    MemoryPeek peek;
    void* peekContext;
    rc_runtime_t rcheevosRuntime;
    std::mutex runtimeLock;

    std::list<RAAchievement> loadedAchievements;
    std::list<RALeaderboard> loadedLeaderboards;
    bool isRichPresenceEnabled;

    // Failed peeks, logged once per session and counted; guarded by runtimeLock
    unsigned unmappedPeekCount = 0;
    unsigned unsupportedPeekSizeCount = 0;

    // guarded by runtimeLock; the buffer is kept between states (the handler's and the DS read), as the rewind saves one every few frames
    ProgressHandler* progressHandler = nullptr;
    std::vector<melonDS::u8> progressBuffer;

    static RetroAchievementsManager* activeInstance;
    static std::mutex activeInstanceLock;
};

}
}

#endif //RETROACHIEVEMENTSMANAGER_H
