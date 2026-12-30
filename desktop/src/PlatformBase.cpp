// Platform code shared by the desktop frontend and tools/jitverify: opening and checking files, log, threads, sleep and time. The stdio
// wrappers, the semaphore and the mutex are in app/src/main/cpp/PlatformCommon.cpp.
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <string>
#include <thread>
#include <memory>
#include <mutex>
#include <chrono>
#include <system_error>
#ifndef _WIN32
#include <dlfcn.h>
#endif

#include "Platform.h"
#include "Frontend.h"

using namespace melonDS;

namespace Frontend
{

FILE* LogFile = nullptr;
bool VerboseLog = false;

// the log's file and lines
static std::mutex LogLock;

void CloseLogFile()
{
    std::lock_guard guard(LogLock);
    if (LogFile)
        fclose(LogFile);
    LogFile = nullptr;
}

}

namespace melonDS::Platform
{

static std::string ModeString(FileMode mode, bool exists)
{
    std::string str;
    if (mode & FileMode::Append)
        str = (mode & FileMode::Read) ? "a+" : "a";
    else if (mode & FileMode::Write)
    {
        if ((mode & FileMode::Preserve) && exists)
            str = "r+";
        else
            str = (mode & FileMode::Read) ? "w+" : "w";
    }
    else
        str = "r";

    if (!(mode & FileMode::Text))
        str += 'b';
    return str;
}

std::string GetLocalFilePath(const std::string& filename)
{
    return filename;
}

FileHandle* OpenFile(const std::string& path, FileMode mode)
{
    if ((mode & (FileMode::ReadWrite | FileMode::Append)) == FileMode::None)
        return nullptr;

    bool exists = FileExists(path);
    if ((mode & FileMode::NoCreate) && !exists && (mode & FileMode::Write))
        return nullptr;

    FILE* f = fopen(path.c_str(), ModeString(mode, exists).c_str());
    return reinterpret_cast<FileHandle*>(f);
}

FileHandle* OpenLocalFile(const std::string& path, FileMode mode)
{
    return OpenFile(GetLocalFilePath(path), mode);
}

bool FileExists(const std::string& name)
{
    FILE* f = fopen(name.c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

bool LocalFileExists(const std::string& name)
{
    return FileExists(GetLocalFilePath(name));
}

bool CheckFileWritable(const std::string& filepath)
{
    FILE* f = fopen(filepath.c_str(), "ab");
    if (!f) return false;
    fclose(f);
    return true;
}

bool CheckLocalFileWritable(const std::string& filepath)
{
    return CheckFileWritable(GetLocalFilePath(filepath));
}

void Log(LogLevel level, const char* fmt, ...)
{
    // everything goes to the log file, debug lines only to the console with --verbose
    std::lock_guard<std::mutex> guard(Frontend::LogLock);
    va_list args;
    if (Frontend::LogFile)
    {
        va_start(args, fmt);
        vfprintf(Frontend::LogFile, fmt, args);
        va_end(args);
        fflush(Frontend::LogFile);
    }
    if (level == LogLevel::Debug && !Frontend::VerboseLog)
        return;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}

struct Thread
{
    std::thread Handle;
};

Thread* Thread_Create(std::function<void()> func, const char* name)
{
    auto thread = std::make_unique<Thread>();
    try
    {
        thread->Handle = std::thread(std::move(func));
    }
    catch (const std::system_error& error)
    {
        Log(LogLevel::Error, "Failed to create thread %s (%s)\n", name ? name : "", error.what());
        return nullptr;
    }
    return thread.release();
}

void Thread_LowerPriority() {}

void Thread_Free(Thread* thread)
{
    if (!thread) return;
    if (thread->Handle.joinable()) thread->Handle.detach();
    delete thread;
}

void Thread_Wait(Thread* thread)
{
    if (!thread) return;
    if (thread->Handle.joinable()) thread->Handle.join();
}

void Sleep(u64 usecs)
{
    std::this_thread::sleep_for(std::chrono::microseconds(usecs));
}

u64 GetMSCount()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

u64 GetUSCount()
{
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

#ifdef _WIN32
DynamicLibrary* DynamicLibrary_Load(const char* lib) { return nullptr; }
void DynamicLibrary_Unload(DynamicLibrary* lib) {}
void* DynamicLibrary_LoadFunction(DynamicLibrary* lib, const char* name) { return nullptr; }
#else
// tools/jitverify on Android: the JIT's fast memory gets ASharedMemory_create from libandroid.so
DynamicLibrary* DynamicLibrary_Load(const char* lib) { return reinterpret_cast<DynamicLibrary*>(dlopen(lib, RTLD_NOW | RTLD_LOCAL)); }
void DynamicLibrary_Unload(DynamicLibrary* lib) { if (lib) dlclose(lib); }
void* DynamicLibrary_LoadFunction(DynamicLibrary* lib, const char* name) { return lib ? dlsym(lib, name) : nullptr; }
#endif


}
