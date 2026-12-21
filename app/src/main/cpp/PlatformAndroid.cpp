/*
    Copyright 2016-2019 StapleButter

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#include <atomic>
#include <cassert>
#include <chrono>
#include <dlfcn.h>
#include <filesystem>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <semaphore.h>
#include <pthread.h>
#include <unistd.h>
#include "pcap/pcap.h"
#include "Platform.h"
#include "MelonDS.h"
#include "MelonDSAudio.h"
#include "ROMManager.h"
#include "PlatformAndroid.h"
#include "MelonInstance.h"
#include "MelonLog.h"
#include "MonotonicClock.h"
#include "debug/DebugLog.h"
#include "net/MPInterface.h"

using namespace melonDS;

namespace melonDS
{
namespace Platform
{
    typedef struct
    {
        int val;
        pthread_mutex_t mutex;
        pthread_cond_t cond;
    } AndroidSemaphore;

    typedef struct
    {
        pthread_t ID;
        std::function<void()> Func;
        std::string Name;
        // The kernel thread ID, set once the thread has started (0 until then)
        std::atomic<pid_t> Tid;
    } AndroidThread;

    typedef pthread_mutex_t AndroidMutex;

    void* ThreadEntry(void* data)
    {
        AndroidThread* thread = (AndroidThread*)data;
        // Named from the thread itself, so the name is there before it runs any code (Linux names are at most 15 characters)
        if (!thread->Name.empty())
            pthread_setname_np(pthread_self(), thread->Name.substr(0, 15).c_str());
        thread->Tid.store(gettid(), std::memory_order_release);
        thread->Func();
        return nullptr;
    }

    pid_t GetThreadTid(Thread* thread)
    {
        return ((AndroidThread*) thread)->Tid.load(std::memory_order_acquire);
    }

    void SignalStop(StopReason reason, void* userdata)
    {
        // The lines that led up to the stop (a bad exception region, say) go out before the app reacts to it
        LogQueue::flush();
        MelonDSAndroid::frontendContext.eventMessenger->onEmulatorStop(reason);
    }

    constexpr char AccessMode(FileMode mode, bool fileExists)
    {
        if (mode & FileMode::Append)
            return  'a';

        if (!(mode & FileMode::Write))
            // If we're only opening the file for reading...
            return 'r';

        if (mode & (FileMode::NoCreate))
            // If we're not allowed to create a new file...
            return 'r'; // Open in "r+" mode (IsExtended will add the "+")

        if ((mode & FileMode::Preserve) && fileExists)
            // If we're not allowed to overwrite a file that already exists...
            return 'r'; // Open in "r+" mode (IsExtended will add the "+")

        return 'w';
    }

    constexpr bool IsExtended(FileMode mode)
    {
        // fopen's "+" flag always opens the file for read/write
        return (mode & FileMode::ReadWrite) == FileMode::ReadWrite;
    }

    static std::string GetModeString(FileMode mode, bool fileExists)
    {
        std::string modeString;

        modeString += AccessMode(mode, fileExists);

        if (IsExtended(mode))
            modeString += '+';

        if (!(mode & FileMode::Text))
            modeString += 'b';

        return modeString;
    }

    FileHandle* OpenFile(const std::string& path, FileMode mode)
    {
        if ((mode & (FileMode::ReadWrite | FileMode::Append)) == FileMode::None)
        { // If we aren't reading or writing, then we can't open the file
            Log(LogLevel::Error, "Attempted to open \"%s\" in neither read nor write mode (FileMode 0x%x)\n", path.c_str(), mode);
            return nullptr;
        }

        if (path.empty())
        {
            return nullptr;
        }

        // If it's a standard absolute file path, open it a simple file. If not, delegate to the file handler
        if (path[0] == '/')
        {
            bool fileExists = access(path.c_str(), F_OK) == 0;
            std::string modeString = GetModeString(mode, fileExists);
            bool mustExist = (mode & FileMode::NoCreate) != 0;
            if (mustExist)
            {
                if (fileExists)
                    return reinterpret_cast<FileHandle*>(fopen(path.c_str(), modeString.c_str()));
                else
                    return nullptr;
            }
            else
                return reinterpret_cast<FileHandle*>(fopen(path.c_str(), modeString.c_str()));
        }
        else
        {
            return reinterpret_cast<FileHandle*>(MelonDSAndroid::fileHandler->open(path.c_str(), mode));
        }
    }

    FileHandle* OpenLocalFile(const std::string& path, FileMode mode)
    {
        if (path.empty())
            return nullptr;

        // Always open file as absolute
        return OpenFile(path, mode);
    }

    FileHandle* OpenInternalFile(const std::string path, FileMode mode)
    {
        std::filesystem::path fullFilePath = MelonDSAndroid::frontendContext.internalFilesDir;
        fullFilePath /= path;
        return OpenFile(fullFilePath, mode);
    }

    bool CloseFile(FileHandle* file)
    {
        return fclose(reinterpret_cast<FILE *>(file)) == 0;
    }

    bool IsEndOfFile(FileHandle* file)
    {
        return feof(reinterpret_cast<FILE *>(file)) != 0;
    }

    bool FileReadLine(char* str, int count, FileHandle* file)
    {
        return fgets(str, count, reinterpret_cast<FILE *>(file)) != nullptr;
    }

    bool FileExists(const std::string& name)
    {
        FileHandle* f = OpenFile(name, FileMode::Read);
        if (!f) return false;
        CloseFile(f);
        return true;
    }

    bool LocalFileExists(const std::string& name)
    {
        FileHandle* f = OpenLocalFile(name, FileMode::Read);
        if (!f) return false;
        CloseFile(f);
        return true;
    }

    bool CheckFileWritable(const std::string& filepath)
    {
        FileHandle* file = Platform::OpenFile(filepath.c_str(), FileMode::Read);

        if (file)
        {
            // if the file exists, check if it can be opened for writing.
            Platform::CloseFile(file);
            file = Platform::OpenFile(filepath.c_str(), FileMode::Append);
            if (file)
            {
                Platform::CloseFile(file);
                return true;
            }
            else return false;
        }
        else
        {
            // if the file does not exist, create a temporary file to check, to avoid creating an empty file.
            // TODO: Check if folder is writable?
            return true;
        }
    }

    bool CheckLocalFileWritable(const std::string& name)
    {
        FileHandle* file = Platform::OpenLocalFile(name.c_str(), FileMode::Append);
        if (file)
        {
            Platform::CloseFile(file);
            return true;
        }
        else return false;
    }

    u64 FilePosition(FileHandle* file)
    {
        return ftell(reinterpret_cast<FILE *>(file));
    }

    bool FileSeek(FileHandle* file, s64 offset, FileSeekOrigin origin)
    {
        int stdorigin;
        switch (origin)
        {
            case FileSeekOrigin::Start: stdorigin = SEEK_SET; break;
            case FileSeekOrigin::Current: stdorigin = SEEK_CUR; break;
            case FileSeekOrigin::End: stdorigin = SEEK_END; break;
        }

        return fseek(reinterpret_cast<FILE *>(file), offset, stdorigin) == 0;
    }

    void FileRewind(FileHandle* file)
    {
        rewind(reinterpret_cast<FILE *>(file));
    }

    u64 FileRead(void* data, u64 size, u64 count, FileHandle* file)
    {
        return fread(data, size, count, reinterpret_cast<FILE *>(file));
    }

    bool FileFlush(FileHandle* file)
    {
        return fflush(reinterpret_cast<FILE *>(file)) == 0;
    }

    u64 FileWrite(const void* data, u64 size, u64 count, FileHandle* file)
    {
        return fwrite(data, size, count, reinterpret_cast<FILE *>(file));
    }

    u64 FileWriteFormatted(FileHandle* file, const char* fmt, ...)
    {
        if (fmt == nullptr)
            return 0;

        va_list args;
        va_start(args, fmt);
        u64 ret = vfprintf(reinterpret_cast<FILE *>(file), fmt, args);
        va_end(args);
        return ret;
    }

    u64 FileLength(FileHandle* file)
    {
        FILE* stdfile = reinterpret_cast<FILE *>(file);
        long pos = ftell(stdfile);
        fseek(stdfile, 0, SEEK_END);
        long len = ftell(stdfile);
        fseek(stdfile, pos, SEEK_SET);
        return len;
    }

    // "%s" or "%s\n", checked on the format string itself since the core's literals and ours may not be merged
    static bool isPlainStringFormat(const char* fmt)
    {
        return fmt[0] == '%' && fmt[1] == 's' && (fmt[2] == '\0' || (fmt[2] == '\n' && fmt[3] == '\0'));
    }

    void Log(LogLevel level, const char* fmt, ...)
    {
        if (fmt == nullptr)
            return;

        // Debug lines cost one check unless the debug log is on; the game's own NO$GBA prints are kept.
        if (level == LogLevel::Debug && !DebugLog::isEnabled() && !isPlainStringFormat(fmt))
            return;

        // Budgeted, then queued for the log writer thread; repeated core lines collapse while the debug log is on.
        va_list args;
        va_start(args, fmt);
        DebugLog::logCoreMessage(level, fmt, args);
        va_end(args);
    }

    Thread* Thread_Create(std::function<void()> func, const char* name)
    {
        AndroidThread* data = new AndroidThread;
        data->Func = func;
        data->Name = name ? name : "";
        data->Tid.store(0, std::memory_order_relaxed);
        int result = pthread_create(&data->ID, nullptr, ThreadEntry, data);
        if (result != 0)
        {
            // Null tells the caller there's no thread, and Thread_Wait and Thread_Free accept it, so callers that don't check stay safe
            Log(LogLevel::Error, "Failed to create thread %s (error %d)\n", data->Name.c_str(), result);
            delete data;
            return nullptr;
        }
        return (Thread*) data;
    }

    void Thread_Free(Thread* thread)
    {
        delete (AndroidThread*)thread;
    }

    void Thread_Wait(Thread* thread)
    {
        if (thread == nullptr)
            return;

        pthread_t pthread = ((AndroidThread*) thread)->ID;
        pthread_join(pthread, NULL);
    }

    // The Compute batch shows its message once it has run this long, so a warm start's batches never do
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
        // The batch's first call (after its first program, so the time counts from there; a SporkGL-only batch starts
        // past 1). Release: the UI thread that sees the start sees this batch's progress, not the last one's.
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

    Semaphore* Semaphore_Create()
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) malloc(sizeof(AndroidSemaphore));
        pthread_mutex_init(&semaphore->mutex, NULL);
        pthread_cond_init(&semaphore->cond, NULL);
        semaphore->val = 0;
        return (Semaphore*) semaphore;
    }

    void Semaphore_Free(Semaphore* sema)
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) sema;
        pthread_mutex_destroy(&semaphore->mutex);
        pthread_cond_destroy(&semaphore->cond);
        free(semaphore);
    }

    void Semaphore_Reset(Semaphore* sema)
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) sema;
        pthread_mutex_lock(&semaphore->mutex);
        semaphore->val = 0;
        pthread_cond_broadcast(&semaphore->cond);
        pthread_mutex_unlock(&semaphore->mutex);
    }

    void Semaphore_Wait(Semaphore* sema)
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) sema;
        pthread_mutex_lock(&semaphore->mutex);
        while (semaphore->val == 0)
            pthread_cond_wait(&semaphore->cond, &semaphore->mutex);

        semaphore->val--;
        pthread_mutex_unlock(&semaphore->mutex);
    }

    bool Semaphore_TryWait(Semaphore* sema, int timeout_ms)
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) sema;
        pthread_mutex_lock(&semaphore->mutex);

        if (semaphore->val == 0 && timeout_ms > 0)
        {
            // pthread_cond_timedwait takes an absolute time on the cond's clock (CLOCK_REALTIME by default)
            timespec deadline {};
            clock_gettime(CLOCK_REALTIME, &deadline);
            deadline.tv_sec += timeout_ms / 1000;
            deadline.tv_nsec += (long) (timeout_ms % 1000) * 1000000;
            if (deadline.tv_nsec >= 1000000000)
            {
                deadline.tv_sec++;
                deadline.tv_nsec -= 1000000000;
            }

            int waitResult = 0;
            while (semaphore->val == 0 && waitResult == 0)
                waitResult = pthread_cond_timedwait(&semaphore->cond, &semaphore->mutex, &deadline);
        }

        // as the desktop's: take one if there is one now, and always unlock
        bool result = semaphore->val > 0;
        if (result)
            semaphore->val--;
        pthread_mutex_unlock(&semaphore->mutex);
        return result;
    }

    void Semaphore_Post(Semaphore* sema, int count)
    {
        AndroidSemaphore* semaphore = (AndroidSemaphore*) sema;
        pthread_mutex_lock(&semaphore->mutex);
        semaphore->val += count;
        pthread_cond_broadcast(&semaphore->cond);
        pthread_mutex_unlock(&semaphore->mutex);
    }

    Mutex* Mutex_Create() {
        AndroidMutex* mutex = (AndroidMutex*) malloc(sizeof(AndroidMutex));
        pthread_mutex_init(mutex, nullptr);
        return (Mutex*) mutex;
    }

    void Mutex_Free(Mutex* mutex) {
        pthread_mutex_destroy((AndroidMutex*) mutex);
        free((AndroidMutex*) mutex);
    }

    void Mutex_Lock(Mutex* mutex) {
        pthread_mutex_lock((AndroidMutex*) mutex);
    }

    void Mutex_Unlock(Mutex* mutex) {
        pthread_mutex_unlock((AndroidMutex*) mutex);
    }

    bool Mutex_TryLock(Mutex* mutex) {
        return pthread_mutex_trylock((AndroidMutex*) mutex) == 0;
    }

    void WriteNDSSave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (emulatorInstance)
            emulatorInstance->requestNdsSaveWrite(savedata, savelen, writeoffset, writelen);
    }

    void WriteGBASave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (emulatorInstance)
            emulatorInstance->requestGbaSaveWrite(savedata, savelen, writeoffset, writelen);
    }

    void SyncNDSSave(const u8* savedata, u32 savelen, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (emulatorInstance)
            emulatorInstance->syncNdsSaveFromState(savedata, savelen);
    }

    void SyncGBASave(const u8* savedata, u32 savelen, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (emulatorInstance)
            emulatorInstance->syncGbaSaveFromState(savedata, savelen);
    }

    void WriteFirmware(const Firmware& firmware, u32 writeoffset, u32 writelen, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (!emulatorInstance)
            return;

        if (firmware.GetHeader().Identifier != GENERATED_FIRMWARE_IDENTIFIER)
        { // If this is not the default built-in firmware...
            // ...then write the whole thing back.
            emulatorInstance->requestFirmwareSaveWrite(firmware.Buffer(), firmware.Length(), writeoffset, writelen);
        }
        else
        {
            u32 eapstart = firmware.GetExtendedAccessPointOffset();
            u32 eapend = eapstart + sizeof(firmware.GetExtendedAccessPoints());

            u32 apstart = firmware.GetWifiAccessPointOffset();
            u32 apend = apstart + sizeof(firmware.GetAccessPoints());

            // assert that the extended access points come just before the regular ones
            assert(eapend == apstart);

            if (eapstart <= writeoffset && writeoffset < apend)
            { // If we're writing to the access points...
                const u8* buffer = firmware.GetExtendedAccessPointPosition();
                u32 length = sizeof(firmware.GetExtendedAccessPoints()) + sizeof(firmware.GetAccessPoints());
                emulatorInstance->requestFirmwareSaveWrite(buffer, length, writeoffset - eapstart, writelen);
            }
        }
    }

    void WriteDateTime(int year, int month, int day, int hour, int minute, int second, void* userdata)
    {
        // TODO
    }

    void MP_Begin(void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        MPInterface::Get().Begin(emulatorInstance->getInstanceId());
    }

    void MP_End(void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        MPInterface::Get().End(emulatorInstance->getInstanceId());
    }

    int MP_SendPacket(u8* data, int len, u64 timestamp, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().SendPacket(emulatorInstance->getInstanceId(), data, len, timestamp);
    }

    int MP_RecvPacket(u8* data, u64* timestamp, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().RecvPacket(emulatorInstance->getInstanceId(), data, timestamp);
    }

    int MP_SendCmd(u8* data, int len, u64 timestamp, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().SendCmd(emulatorInstance->getInstanceId(), data, len, timestamp);
    }

    int MP_SendReply(u8* data, int len, u64 timestamp, u16 aid, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().SendReply(emulatorInstance->getInstanceId(), data, len, timestamp, aid);
    }

    int MP_SendAck(u8* data, int len, u64 timestamp, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().SendAck(emulatorInstance->getInstanceId(), data, len, timestamp);
    }

    int MP_RecvHostPacket(u8* data, u64* timestamp, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().RecvHostPacket(emulatorInstance->getInstanceId(), data, timestamp);
    }

    u16 MP_RecvReplies(u8* data, u64 timestamp, u16 aidmask, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return MPInterface::Get().RecvReplies(emulatorInstance->getInstanceId(), data, timestamp, aidmask);
    }

    int Net_SendPacket(u8* data, int len, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return emulatorInstance->sendNetPacket(data, len);
    }

    int Net_RecvPacket(u8* data, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        return emulatorInstance->receiveNetPacket(data);
    }

    void Sleep(u64 usecs)
    {
        usleep(usecs);
    }

    void Mic_Start(void* userdata)
    {
        MelonDSAndroid::enableMic();
    }

    void Mic_Stop(void* userdata)
    {
        MelonDSAndroid::disableMic();
    }

    int Mic_ReadInput(s16* data, int maxlength, void* userdata)
    {
        return MelonDSAndroid::readMic(data, maxlength);
    }

    u64 GetMSCount()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void Camera_Start(int num, void* userdata)
    {
        MelonDSAndroid::cameraHandler->startCamera(num);
    }

    void Camera_Stop(int num, void* userdata)
    {
        MelonDSAndroid::cameraHandler->stopCamera(num);
    }

    void Camera_CaptureFrame(int num, u32* frame, int width, int height, bool yuv, void* userdata)
    {
        MelonDSAndroid::cameraHandler->captureFrame(num, frame, width, height, yuv);
    }

    bool Addon_KeyDown(KeyType type, void* userdata)
    {
        return false;
    }

    void Addon_RumbleStart(u32 len, void* userdata)
    {
        MelonDSAndroid::frontendContext.eventMessenger->onRumbleStart(len);
    }

    void Addon_RumbleStop(void* userdata)
    {
        MelonDSAndroid::frontendContext.eventMessenger->onRumbleStop();
    }

    float Addon_MotionQuery(MotionQueryType type, void* userdata)
    {
        auto emulatorInstance = (MelonDSAndroid::MelonInstance*) userdata;
        if (emulatorInstance)
            return emulatorInstance->getMotionData(type);

        // Fallback: return gravity on Z axis (rest position), 0 for everything else
        if (type == MotionAccelerationZ)
            return 9.80665f;
        return 0.0f;
    }

    DynamicLibrary* DynamicLibrary_Load(const char* lib)
    {
        void* library = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
        return reinterpret_cast<DynamicLibrary*>(library);
    }

    void DynamicLibrary_Unload(DynamicLibrary* lib)
    {
        dlclose(reinterpret_cast<void*>(lib));
    }

    void* DynamicLibrary_LoadFunction(DynamicLibrary* lib, const char* name)
    {
        void* library = reinterpret_cast<void*>(lib);
        return dlsym(library, name);
    }
}

}