#ifndef DEBUGLOG_H
#define DEBUGLOG_H

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include "LogQueue.h"
#include "MelonLog.h"
#include "Platform.h"

namespace melonDS { class NDS; }

/** Opt-in debug logging, on while the debug log recorder runs; off costs only the [isEnabled] check. */
namespace DebugLog
{

extern std::atomic_bool enabled;

inline bool isEnabled()
{
    return enabled.load(std::memory_order_relaxed);
}

void setEnabled(bool isEnabled);

/** Starts the log queue's writer thread with the drop reports; safe to call more than once. */
void startLogQueue();

/** LOG_INFO_QUEUED([tag], ...) while the debug log is on, nothing otherwise. */
#define LOG_DEBUGLOG(tag, ...) \
    do \
    { \
        if (::DebugLog::isEnabled()) [[unlikely]] \
            LOG_INFO_QUEUED(tag, __VA_ARGS__); \
    } while (0)

/** Queues a core message for logcat after per-call-site and overall budgets, collapsing repeats while the debug log is on. */
void logCoreMessage(melonDS::Platform::LogLevel level, const char* format, va_list args);

/** Takes one line from Lua log()'s per-second budget, counting it as dropped if none is left. */
bool takeLuaLogBudget();

/** Emulator thread, after every frame while the debug log is on: heartbeat, GPU and audio stats, plus rate-limited reports. */
void onFrame(melonDS::NDS& nds, bool isFastForward, float fps, int64_t lastFrameWorkNs);

/** Logs what the core was set up with at game start or reset; emulator thread or while parked. */
void logGameStart(melonDS::NDS& nds, const char* reason, bool hasRomCrc32, uint32_t romCrc32);

}

#endif //DEBUGLOG_H
