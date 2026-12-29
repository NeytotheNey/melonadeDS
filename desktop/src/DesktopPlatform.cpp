// Desktop part of the core's Platform layer; multiplayer, camera and AAC are stubs.
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "Platform.h"
#include "PlatformAndroid.h"
#include "SPI_Firmware.h"
#include "FrontendContext.h"
#include "MelonInstance.h"

#include "DesktopEventMessenger.h"
#include "MicInput.h"

using namespace melonDS;

namespace melonDS::Platform
{

static MelonDSAndroid::MelonInstance* Instance(void* userdata)
{
    return static_cast<MelonDSAndroid::MelonInstance*>(userdata);
}

void SignalStop(StopReason reason, void* userdata)
{
    Log(LogLevel::Info, "emulator stopped, reason %d\n", (int)reason);
    if (MelonDSAndroid::frontendContext.eventMessenger)
        MelonDSAndroid::frontendContext.eventMessenger->onEmulatorStop(reason);
}

FileHandle* OpenInternalFile(const std::string path, FileMode mode)
{
    std::filesystem::path fullPath = MelonDSAndroid::frontendContext.internalFilesDir;
    fullPath /= path;
    return OpenFile(fullPath.string(), mode);
}

// only the app's performance hints use it
pid_t GetThreadTid(Thread* thread)
{
    return 0;
}

void WriteNDSSave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
{
    if (auto instance = Instance(userdata))
        instance->requestNdsSaveWrite(savedata, savelen, writeoffset, writelen);
}

void WriteGBASave(const u8* savedata, u32 savelen, u32 writeoffset, u32 writelen, void* userdata)
{
    if (auto instance = Instance(userdata))
        instance->requestGbaSaveWrite(savedata, savelen, writeoffset, writelen);
}

void SyncNDSSave(const u8* savedata, u32 savelen, void* userdata)
{
    if (auto instance = Instance(userdata))
        instance->syncNdsSaveFromState(savedata, savelen);
}

void SyncGBASave(const u8* savedata, u32 savelen, void* userdata)
{
    if (auto instance = Instance(userdata))
        instance->syncGbaSaveFromState(savedata, savelen);
}

void WriteFirmware(const Firmware& firmware, u32 writeoffset, u32 writelen, void* userdata)
{
    // not to the instance, which would write into the user's own dump of a DSi's
    auto messenger = static_cast<Frontend::DesktopEventMessenger*>(MelonDSAndroid::frontendContext.eventMessenger.get());
    if (messenger && messenger->OnFirmwareWrite)
        messenger->OnFirmwareWrite(firmware);
}

// the RTC follows the PC clock
void WriteDateTime(int year, int month, int day, int hour, int minute, int second, void* userdata) {}

static MelonDSAndroid::LanSession* Lan(void* userdata)
{
    auto instance = Instance(userdata);
    return instance ? instance->getLanSession().get() : nullptr;
}

void MP_Begin(void* userdata)
{
    if (auto lan = Lan(userdata))
        lan->begin();
}

void MP_End(void* userdata)
{
    if (auto lan = Lan(userdata))
        lan->end();
}

int MP_SendPacket(u8* data, int len, u64 timestamp, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->sendPacket(data, len, timestamp) : 0;
}

int MP_RecvPacket(u8* data, u64* timestamp, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->receivePacket(data, timestamp) : 0;
}

int MP_SendCmd(u8* data, int len, u64 timestamp, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->sendCommand(data, len, timestamp) : 0;
}

int MP_SendReply(u8* data, int len, u64 timestamp, u16 aid, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->sendReply(data, len, timestamp, aid) : 0;
}

int MP_SendEarlyReply(u8* data, int len, u64 timestamp, u16 aid, u64 lastCmd, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->sendEarlyReply(data, len, timestamp, aid, lastCmd) : 0;
}

int MP_SendAck(u8* data, int len, u64 timestamp, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->sendAck(data, len, timestamp) : 0;
}

int MP_RecvHostPacket(u8* data, u64* timestamp, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->receiveHostPacket(data, timestamp) : 0;
}

u16 MP_RecvReplies(u8* data, u64 timestamp, u16 aidmask, void* userdata)
{
    auto lan = Lan(userdata);
    return lan ? lan->receiveReplies(data, timestamp, aidmask) : 0;
}

int Net_SendPacket(u8* data, int len, void* userdata)
{
    auto instance = Instance(userdata);
    return instance ? instance->sendNetPacket(data, len) : 0;
}

int Net_RecvPacket(u8* data, void* userdata)
{
    auto instance = Instance(userdata);
    return instance ? instance->receiveNetPacket(data) : 0;
}

void Camera_Start(int num, void* userdata) {}
void Camera_Stop(int num, void* userdata) {}
void Camera_CaptureFrame(int num, u32* frame, int width, int height, bool yuv, void* userdata)
{
    memset(frame, 0, width * height * (yuv ? 2 : 4));
}

// the desktop only sets its own messenger
static Frontend::MicInput* Mic()
{
    auto* messenger = static_cast<Frontend::DesktopEventMessenger*>(MelonDSAndroid::frontendContext.eventMessenger.get());
    return messenger ? messenger->Mic : nullptr;
}

void Mic_Start(void* userdata)
{
    if (Frontend::MicInput* mic = Mic())
        mic->Start();
}

void Mic_Stop(void* userdata)
{
    if (Frontend::MicInput* mic = Mic())
        mic->Stop();
}

int Mic_ReadInput(s16* data, int maxlength, void* userdata)
{
    Frontend::MicInput* mic = Mic();
    return mic ? mic->Read(data, maxlength) : 0;
}

AACDecoder* AAC_Init() { return nullptr; }
void AAC_DeInit(AACDecoder* dec) {}
bool AAC_Configure(AACDecoder* dec, int frequency, int channels) { return false; }
bool AAC_DecodeFrame(AACDecoder* dec, const void* input, int inputlen, void* output, int outputlen) { return false; }

bool Addon_KeyDown(KeyType type, void* userdata) { return false; }

void Addon_RumbleStart(u32 len, void* userdata)
{
    if (MelonDSAndroid::frontendContext.eventMessenger)
        MelonDSAndroid::frontendContext.eventMessenger->onRumbleStart((int)len);
}

void Addon_RumbleStop(void* userdata)
{
    if (MelonDSAndroid::frontendContext.eventMessenger)
        MelonDSAndroid::frontendContext.eventMessenger->onRumbleStop();
}

float Addon_MotionQuery(MotionQueryType type, void* userdata)
{
    auto instance = Instance(userdata);
    return instance ? instance->getMotionData(type) : 0;
}

}
