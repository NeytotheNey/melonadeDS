// The core's Platform calls that the app (PlatformAndroid.cpp), the desktop and tools/jitverify (desktop/src/PlatformBase.cpp) share: the
// stdio wrappers for an open file, the semaphore, the mutex and the shader build's progress. Each frontend keeps the rest: opening and
// checking files, threads, the log and the callbacks.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>

#include "MonotonicClock.h"
#include "Platform.h"
#include "PlatformAndroid.h"

using namespace melonDS;

namespace melonDS::Platform
{

// A shader build shows its message once it has run this long, so a warm start's batches never do
constexpr int64_t SHADER_BUILD_SHOWN_AFTER_NS = 1000000000;

// Written by the emulator thread, read by the UI thread: the batch's start (0 when none runs) and (done << 16) | count
static std::atomic<int64_t> shaderBatchStartNs {0};
static std::atomic<int> shaderBatchProgress {0};

void ShaderCompileProgress(int current, int count)
{
    if (current >= count)
    {
        shaderBatchStartNs.store(0, std::memory_order_relaxed);
        return;
    }
    shaderBatchProgress.store((current << 16) | count, std::memory_order_relaxed);
    // The batch's first call (a SporkGL-only batch starts past 1) sets the start, released so a UI thread that sees it sees this batch's progress
    if (shaderBatchStartNs.load(std::memory_order_relaxed) == 0)
        shaderBatchStartNs.store(monotonicNanos(), std::memory_order_release);
}

int GetShownShaderBuild()
{
    int64_t start = shaderBatchStartNs.load(std::memory_order_acquire);
    if (start == 0 || monotonicNanos() - start < SHADER_BUILD_SHOWN_AFTER_NS)
        return 0;
    return shaderBatchProgress.load(std::memory_order_relaxed);
}

bool CloseFile(FileHandle* file)
{
    return fclose(reinterpret_cast<FILE*>(file)) == 0;
}

bool IsEndOfFile(FileHandle* file)
{
    return feof(reinterpret_cast<FILE*>(file)) != 0;
}

bool FileReadLine(char* str, int count, FileHandle* file)
{
    return fgets(str, count, reinterpret_cast<FILE*>(file)) != nullptr;
}

u64 FilePosition(FileHandle* file)
{
    return (u64)ftello64(reinterpret_cast<FILE*>(file));
}

bool FileSeek(FileHandle* file, s64 offset, FileSeekOrigin origin)
{
    int stdorigin = SEEK_SET;
    switch (origin)
    {
    case FileSeekOrigin::Start: stdorigin = SEEK_SET; break;
    case FileSeekOrigin::Current: stdorigin = SEEK_CUR; break;
    case FileSeekOrigin::End: stdorigin = SEEK_END; break;
    }
    return fseeko64(reinterpret_cast<FILE*>(file), offset, stdorigin) == 0;
}

void FileRewind(FileHandle* file)
{
    rewind(reinterpret_cast<FILE*>(file));
}

u64 FileRead(void* data, u64 size, u64 count, FileHandle* file)
{
    return fread(data, size, count, reinterpret_cast<FILE*>(file));
}

bool FileFlush(FileHandle* file)
{
    return fflush(reinterpret_cast<FILE*>(file)) == 0;
}

u64 FileWrite(const void* data, u64 size, u64 count, FileHandle* file)
{
    return fwrite(data, size, count, reinterpret_cast<FILE*>(file));
}

u64 FileWriteFormatted(FileHandle* file, const char* fmt, ...)
{
    if (fmt == nullptr)
        return 0;

    va_list args;
    va_start(args, fmt);
    int ret = vfprintf(reinterpret_cast<FILE*>(file), fmt, args);
    va_end(args);
    return ret < 0 ? 0 : (u64)ret;
}

u64 FileLength(FileHandle* file)
{
    FILE* f = reinterpret_cast<FILE*>(file);
    s64 pos = ftello64(f);
    // a file without an end to seek to has no length, which is more than any caller takes; 0 would look like an empty file
    s64 len = fseeko64(f, 0, SEEK_END) == 0 ? ftello64(f) : -1;
    fseeko64(f, pos, SEEK_SET);
    return (u64)len;
}

struct Semaphore
{
    std::mutex Lock;
    std::condition_variable Cond;
    int Count = 0;
};

Semaphore* Semaphore_Create()
{
    return new Semaphore();
}

void Semaphore_Free(Semaphore* sema)
{
    delete sema;
}

void Semaphore_Reset(Semaphore* sema)
{
    std::lock_guard<std::mutex> lock(sema->Lock);
    sema->Count = 0;
}

void Semaphore_Wait(Semaphore* sema)
{
    std::unique_lock<std::mutex> lock(sema->Lock);
    sema->Cond.wait(lock, [sema]() { return sema->Count > 0; });
    sema->Count--;
}

bool Semaphore_TryWait(Semaphore* sema, int timeout_ms)
{
    std::unique_lock<std::mutex> lock(sema->Lock);
    if (timeout_ms == 0)
    {
        if (sema->Count <= 0) return false;
    }
    else if (!sema->Cond.wait_for(lock, std::chrono::milliseconds(timeout_ms), [sema]() { return sema->Count > 0; }))
        return false;
    sema->Count--;
    return true;
}

void Semaphore_Post(Semaphore* sema, int count)
{
    {
        std::lock_guard<std::mutex> lock(sema->Lock);
        sema->Count += count;
    }
    sema->Cond.notify_all();
}

struct Mutex
{
    std::mutex Lock;
};

Mutex* Mutex_Create()
{
    return new Mutex();
}

void Mutex_Free(Mutex* mutex)
{
    delete mutex;
}

void Mutex_Lock(Mutex* mutex)
{
    mutex->Lock.lock();
}

void Mutex_Unlock(Mutex* mutex)
{
    mutex->Lock.unlock();
}

bool Mutex_TryLock(Mutex* mutex)
{
    return mutex->Lock.try_lock();
}

}
