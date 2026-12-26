#include <algorithm>
#include <cstdint>
#include "rcheevos.h"
#include "ProgressCheck.h"
#include "RetroAchievementsManager.h"
#include "types.h"

using namespace melonDS;


namespace MelonDSAndroid
{
namespace RetroAchievements
{

std::weak_ptr<MelonEventMessenger> RetroAchievementsManager::EventMessenger;
RetroAchievementsManager* RetroAchievementsManager::activeInstance = nullptr;
std::mutex RetroAchievementsManager::activeInstanceLock;

RetroAchievementsManager::RetroAchievementsManager(MemoryPeek peek, void* context) : peek(peek), peekContext(context)
{
    rc_runtime_init(&rcheevosRuntime);
    isRichPresenceEnabled = false;
}

RetroAchievementsManager::~RetroAchievementsManager()
{
    FlushPeekWarnings();
    rc_runtime_destroy(&rcheevosRuntime);
}

bool RetroAchievementsManager::LoadAchievements(std::list<RAAchievement> achievements)
{
    std::unique_lock lock(runtimeLock);

    // A new achievement set starts a new session for the peek warnings
    FlushPeekWarnings();

    for (const auto &achievement : achievements) {
        int result = rc_runtime_activate_achievement(&rcheevosRuntime, achievement.id, achievement.memoryAddress.c_str(), nullptr, 0);
        if (result != RC_OK)
            return false;

        loadedAchievements.push_back(achievement);
    }

    return true;
}

bool RetroAchievementsManager::LoadLeaderboards(std::list<RALeaderboard> leaderboards)
{
    std::unique_lock lock(runtimeLock);

    for (auto &leaderboard : leaderboards) {
        int result = rc_runtime_activate_lboard(&rcheevosRuntime, leaderboard.id, leaderboard.memoryAddress.c_str(), nullptr, 0);
        if (result != RC_OK)
            return false;

        int rcheevosLeaderboardType = rc_parse_format(leaderboard.format.c_str());
        leaderboard.rcheevosFormat = rcheevosLeaderboardType;

        loadedLeaderboards.push_back(leaderboard);
    }

    return true;
}

void RetroAchievementsManager::UnloadEverything()
{
    std::unique_lock lock(runtimeLock);

    for (const auto &achievement : loadedAchievements) {
        rc_runtime_deactivate_achievement(&rcheevosRuntime, achievement.id);
    }
    for (const auto &leaderboard : loadedLeaderboards) {
        rc_runtime_deactivate_lboard(&rcheevosRuntime, leaderboard.id);
    }

    loadedAchievements.clear();
    loadedLeaderboards.clear();
    // rcheevos keeps the old script, which a later set without one would otherwise still show
    isRichPresenceEnabled = false;
    FlushPeekWarnings();
}

bool RetroAchievementsManager::IsSetLoaded()
{
    std::unique_lock lock(runtimeLock);
    if (progressHandler)
        return progressHandler->ProgressSize() > 0;
    return !loadedAchievements.empty() || !loadedLeaderboards.empty() || isRichPresenceEnabled;
}

void RetroAchievementsManager::SetupRichPresence(std::string richPresenceScript)
{
    std::unique_lock lock(runtimeLock);

    rc_runtime_activate_richpresence(&rcheevosRuntime, richPresenceScript.c_str(), nullptr, 0);
    isRichPresenceEnabled = true;
}

std::string RetroAchievementsManager::GetRichPresenceStatus()
{
    char buffer[512];
    FormatRichPresence(buffer, sizeof(buffer));
    return buffer;
}

bool RetroAchievementsManager::FormatRichPresence(char* buffer, size_t size)
{
    if (size == 0)
        return false;

    std::unique_lock lock(runtimeLock);

    buffer[0] = '\0';
    if (!isRichPresenceEnabled)
        return false;

    rc_runtime_get_richpresence(&rcheevosRuntime, buffer, size, PeekMemory, this, nullptr);
    return true;
}

std::vector<RARuntimeAchievement> RetroAchievementsManager::GetRuntimeAchievements()
{
    std::vector<RARuntimeAchievement> achievements(loadedAchievements.size());
    int index = 0;
    for (const auto &item: loadedAchievements)
    {
        RARuntimeAchievement& runtimeAchievement = achievements[index++];
        runtimeAchievement.id = item.id;
        rc_runtime_get_achievement_measured(&rcheevosRuntime, item.id, &runtimeAchievement.value, &runtimeAchievement.target);
    }

    return achievements;
}

bool RetroAchievementsManager::DoSavestate(Savestate* savestate)
{
    std::unique_lock lock(runtimeLock);

    // With a handler, a state without the section (an older desktop one) resets its progress and still loads
    if (progressHandler && !savestate->Saving && !savestate->Error && !savestate->HasSection("RCHV"))
    {
        progressHandler->ResetProgress();
        return true;
    }

    savestate->Section("RCHV");
    // A handler with nothing to save (no game loaded) saves the empty runtime's progress, as before, which the app can read
    if (savestate->Saving && progressHandler && progressHandler->ProgressSize() > 0)
        return SaveHandlerProgress(savestate);
    if (!savestate->Saving && !savestate->Error && progressHandler)
        return LoadHandlerProgress(savestate);

    if (savestate->Saving)
    {
        u32 rcheevosStateSize = (u32) rc_runtime_progress_size(&rcheevosRuntime, nullptr);
        u8* rcheevosStateBuffer = new u8[rcheevosStateSize];
        int result = rc_runtime_serialize_progress_sized(rcheevosStateBuffer, rcheevosStateSize, &rcheevosRuntime, nullptr);
        if (result != RC_OK)
        {
            delete[] rcheevosStateBuffer;
            return false;
        }

        savestate->Var32(&rcheevosStateSize);
        savestate->VarArray(rcheevosStateBuffer, rcheevosStateSize);
        delete[] rcheevosStateBuffer;
    }
    else if (savestate->Error)
    {
        // RCHV section was not found
        return false;
    }
    else
    {
        u32 rcheevosStateSize = 0;
        savestate->Var32(&rcheevosStateSize);
        // The size comes from the file, so it is bounded by the rest of the state, as in LoadHandlerProgress(); an empty one is never valid
        if (savestate->Error || rcheevosStateSize == 0 || rcheevosStateSize > savestate->BufferLength() - savestate->Length())
            return false;

        progressBuffer.resize(rcheevosStateSize);
        savestate->VarArray(progressBuffer.data(), rcheevosStateSize);
        if (savestate->Error)
            return false;

        int result = isProgressWellFormed(progressBuffer.data(), rcheevosStateSize) ? rc_runtime_deserialize_progress_sized(&rcheevosRuntime, progressBuffer.data(), rcheevosStateSize, nullptr) : RC_INVALID_STATE;
        if (result != RC_OK)
            return false;
    }

    return true;
}

bool RetroAchievementsManager::SaveHandlerProgress(Savestate* savestate)
{
    size_t size = progressHandler->ProgressSize();
    if (size > UINT32_MAX)
        return false;

    progressBuffer.resize(size);
    if (!progressHandler->SerializeProgress(progressBuffer.data(), size))
        return false;

    u32 stateSize = (u32) size;
    savestate->Var32(&stateSize);
    savestate->VarArray(progressBuffer.data(), stateSize);
    return !savestate->Error;
}

bool RetroAchievementsManager::LoadHandlerProgress(Savestate* savestate)
{
    u32 stateSize = 0;
    savestate->Var32(&stateSize);
    if (savestate->Error)
        return false;

    // The size comes from the file: one past the rest of the state is a damaged section, whose progress is dropped
    if (stateSize > savestate->BufferLength() - savestate->Length())
    {
        Platform::Log(Platform::LogLevel::Warn, "RCHV section claims %u bytes, more than the state has; achievement progress reset\n", stateSize);
        progressHandler->ResetProgress();
        return true;
    }

    progressBuffer.resize(stateSize);
    savestate->VarArray(progressBuffer.data(), stateSize);
    if (savestate->Error)
        return false;

    // rc_client hands the bytes to the same rcheevos reader, so they go through the same check first
    if (stateSize == 0 || !isProgressWellFormed(progressBuffer.data(), stateSize) || !progressHandler->DeserializeProgress(progressBuffer.data(), stateSize))
    {
        Platform::Log(Platform::LogLevel::Info, "The state's achievement progress doesn't fit the game loaded; it's reset\n");
        progressHandler->ResetProgress();
    }
    return true;
}

size_t RetroAchievementsManager::GetProgressSize()
{
    std::unique_lock lock(runtimeLock);
    return rc_runtime_progress_size(&rcheevosRuntime, nullptr);
}

size_t RetroAchievementsManager::SerializeProgress(u8* buffer, size_t size)
{
    std::unique_lock lock(runtimeLock);
    if (progressHandler)
    {
        size_t handlerSize = progressHandler->ProgressSize();
        return handlerSize > 0 && handlerSize <= size && progressHandler->SerializeProgress(buffer, handlerSize) ? handlerSize : 0;
    }
    // Sized under the same lock: rcheevos' writers trust the sizes this call caches and can write past a smaller buffer
    uint32_t progressSize = rc_runtime_progress_size(&rcheevosRuntime, nullptr);
    if (progressSize == 0 || progressSize > size)
        return 0;
    if (rc_runtime_serialize_progress_sized(buffer, progressSize, &rcheevosRuntime, nullptr) != RC_OK)
        return 0;
    return progressSize;
}

bool RetroAchievementsManager::LoadProgress(const u8* data, size_t size)
{
    std::unique_lock lock(runtimeLock);
    // rcheevos' reader trusts the chunk lengths, so a crafted file could make it loop or read far past the bytes
    bool isWellFormed = isProgressWellFormed(data, size);
    if (progressHandler)
    {
        if (isWellFormed && progressHandler->DeserializeProgress(data, size))
            return true;
        progressHandler->ResetProgress();
        return false;
    }
    if (!isWellFormed)
    {
        rc_runtime_reset(&rcheevosRuntime);
        return false;
    }
    return rc_runtime_deserialize_progress_sized(&rcheevosRuntime, data, (uint32_t) size, nullptr) == RC_OK;
}

void RetroAchievementsManager::SetProgressHandler(ProgressHandler* handler)
{
    std::unique_lock lock(runtimeLock);
    progressHandler = handler;
}

void RetroAchievementsManager::Reset()
{
    std::unique_lock lock(runtimeLock);
    rc_runtime_reset(&rcheevosRuntime);
    if (progressHandler)
        progressHandler->ResetProgress();
    FlushPeekWarnings();
}

void RetroAchievementsManager::FrameUpdate()
{
    std::unique_lock lock(runtimeLock);
    std::unique_lock instanceLock(activeInstanceLock);

    activeInstance = this;
    rc_runtime_do_frame(&rcheevosRuntime, &CheevosEventHandler, &PeekMemory, this, nullptr);
    activeInstance = nullptr;
}

void RetroAchievementsManager::CheevosEventHandler(const rc_runtime_event_t* runtime_event)
{
    auto eventMessenger = RetroAchievementsManager::EventMessenger.lock();
    if (!eventMessenger)
        return;

    switch (runtime_event->type)
    {
        case RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED:
            Platform::Log(Platform::LogLevel::Debug, "Achievement triggered: %d", runtime_event->id);
            eventMessenger->onAchievementTriggered(runtime_event->id);
            break;
        case RC_RUNTIME_EVENT_ACHIEVEMENT_PRIMED:
            Platform::Log(Platform::LogLevel::Debug, "Achievement primed: %d", runtime_event->id);
            eventMessenger->onAchievementPrimed(runtime_event->id);
            break;
        case RC_RUNTIME_EVENT_ACHIEVEMENT_UNPRIMED:
            Platform::Log(Platform::LogLevel::Debug, "Achievement unprimed: %d", runtime_event->id);
            eventMessenger->onAchievementUnprimed(runtime_event->id);
            break;
        case RC_RUNTIME_EVENT_ACHIEVEMENT_PROGRESS_UPDATED:
            unsigned int value;
            unsigned int target;

            rc_runtime_get_achievement_measured(&activeInstance->rcheevosRuntime, runtime_event->id, &value, &target);
            // rcheevos also reports measured achievements with no progress
            if (value > 0)
            {
                char buffer[32];
                rc_runtime_format_achievement_measured(&activeInstance->rcheevosRuntime, runtime_event->id, buffer, sizeof(buffer));
                Platform::Log(Platform::LogLevel::Debug, "Achievement progress update: %d (%d/%d)", runtime_event->id, value, target);
                eventMessenger->onAchievementProgressUpdated(runtime_event->id, value, target, buffer);
            }
            break;
        case RC_RUNTIME_EVENT_LBOARD_STARTED:
            Platform::Log(Platform::LogLevel::Debug, "Leaderboard attempt started: %d", runtime_event->id);
            eventMessenger->onLeaderboardAttemptStarted(runtime_event->id);
            break;
        case RC_RUNTIME_EVENT_LBOARD_CANCELED:
            Platform::Log(Platform::LogLevel::Debug, "Leaderboard attempt canceled: %d", runtime_event->id);
            eventMessenger->onLeaderboardAttemptCanceled(runtime_event->id);
            break;
        case RC_RUNTIME_EVENT_LBOARD_TRIGGERED:
        {
            std::string formattedValue = GetLeaderboardFormattedValue(runtime_event->id, runtime_event->value);
            Platform::Log(Platform::LogLevel::Debug, "Leaderboard attempt completed: %d (%d|%s)", runtime_event->id, runtime_event->value, formattedValue.c_str());
            eventMessenger->onLeaderboardAttemptCompleted(runtime_event->id, runtime_event->value, formattedValue);
            break;
        }
        case RC_RUNTIME_EVENT_LBOARD_UPDATED:
        {
            std::string formattedValue = GetLeaderboardFormattedValue(runtime_event->id, runtime_event->value);
            eventMessenger->onLeaderboardAttemptUpdated(runtime_event->id, formattedValue);
            break;
        }
    }
}

std::string RetroAchievementsManager::GetLeaderboardFormattedValue(int leaderboardId, int value)
{
    auto leaderboard = std::find_if(activeInstance->loadedLeaderboards.begin(), activeInstance->loadedLeaderboards.end(), [=](RALeaderboard l){ return l.id == leaderboardId; });
    char buffer[32];
    if (leaderboard != activeInstance->loadedLeaderboards.end())
        rc_runtime_format_lboard_value(buffer, sizeof(buffer), value, leaderboard->rcheevosFormat);
    else
        buffer[0] = '\0';

    return buffer;
}

void RetroAchievementsManager::FlushPeekWarnings()
{
    if (unmappedPeekCount > 0)
        Platform::Log(Platform::LogLevel::Warn, "Unknown memory peek region: %u peeks returned 0 this session", unmappedPeekCount);
    if (unsupportedPeekSizeCount > 0)
        Platform::Log(Platform::LogLevel::Warn, "Unsupported memory peek size: %u peeks returned 0 this session", unsupportedPeekSizeCount);

    unmappedPeekCount = 0;
    unsupportedPeekSizeCount = 0;
}

unsigned RetroAchievementsManager::PeekMemory(unsigned address, unsigned numBytes, void* ud)
{
    auto manager = (RetroAchievementsManager*) ud;
    bool isSizeSupported = numBytes == 1 || numBytes == 2 || numBytes == 4;
    unsigned value = 0;

    // An unsupported size still asks for the region, with no bytes, so an unknown region is counted first
    if (!manager->peek(manager->peekContext, address, isSizeSupported ? numBytes : 0, value))
    {
        // Expected when a pointer chain follows a null or stale pointer (loading, cutscenes), so only log the first one
        if (manager->unmappedPeekCount++ == 0)
            Platform::Log(Platform::LogLevel::Warn, "Unknown memory peek region. Address: 0x%08X (further ones are suppressed this session)", address);
        return 0;
    }

    if (!isSizeSupported)
    {
        if (manager->unsupportedPeekSizeCount++ == 0)
            Platform::Log(Platform::LogLevel::Warn, "Unsupported memory peek size: %u (further ones are suppressed this session)", numBytes);
        return 0;
    }

    return value;
}

}
}