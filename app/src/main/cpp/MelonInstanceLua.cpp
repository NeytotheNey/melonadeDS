#include <cstring>
#include "MelonInstance.h"
#include "MelonInstanceInternal.h"
#include "NDS.h"
#include "NDSCart.h"

using namespace std;
using namespace melonDS;

namespace MelonDSAndroid
{

void MelonInstance::getLuaGameInfo(std::string& code, std::string& title)
{
    code.clear();
    title.clear();
    if (auto cart = nds->NDSCartSlot.GetCart())
    {
        code.assign(cart->GetHeader().GameCode, strnlen(cart->GetHeader().GameCode, 4));
        title.assign(cart->GetHeader().GameTitle, strnlen(cart->GetHeader().GameTitle, 12));
    }
}

const char* MelonInstance::getLuaScene()
{
    return GameState::getSceneName(gameState.getSceneForScript(nds));
}

template <typename T>
static bool readLuaTcm(ARMv5& arm9, u32 address, T& value)
{
    if (address < arm9.ITCMSize)
    {
        memcpy(&value, &arm9.ITCM[address & (ITCMPhysicalSize - 1)], sizeof(T));
        return true;
    }
    if ((address & arm9.DTCMMask) == arm9.DTCMBase)
    {
        memcpy(&value, &arm9.DTCM[address & (DTCMPhysicalSize - 1)], sizeof(T));
        return true;
    }
    return false;
}

template <typename T>
static bool writeLuaTcm(NDS& nds, u32 address, T value)
{
    ARMv5& arm9 = nds.ARM9;
    if (address < arm9.ITCMSize)
    {
        memcpy(&arm9.ITCM[address & (ITCMPhysicalSize - 1)], &value, sizeof(T));
        // Code can run from ITCM, so drop any JIT block compiled from it (like ARMv5::DataWrite does)
        nds.JIT.CheckAndInvalidate<0, ARMJIT_Memory::memregion_ITCM>(address);
        return true;
    }
    if ((address & arm9.DTCMMask) == arm9.DTCMBase)
    {
        memcpy(&arm9.DTCM[address & (DTCMPhysicalSize - 1)], &value, sizeof(T));
        return true;
    }
    return false;
}

template <typename T>
static T busReadLua(NDS& nds, u32 address, bool isArm9)
{
    if constexpr (sizeof(T) == 1)
        return isArm9 ? nds.ARM9Read8(address) : nds.ARM7Read8(address);
    else if constexpr (sizeof(T) == 2)
        return isArm9 ? nds.ARM9Read16(address) : nds.ARM7Read16(address);
    else
        return isArm9 ? nds.ARM9Read32(address) : nds.ARM7Read32(address);
}

template <typename T>
static void busWriteLua(NDS& nds, u32 address, T value, bool isArm9)
{
    // Through the bus like AR cheats, so that main RAM and shared WRAM writes invalidate the JIT there
    if constexpr (sizeof(T) == 1)
        isArm9 ? nds.ARM9Write8(address, value) : nds.ARM7Write8(address, value);
    else if constexpr (sizeof(T) == 2)
        isArm9 ? nds.ARM9Write16(address, value) : nds.ARM7Write16(address, value);
    else
        isArm9 ? nds.ARM9Write32(address, value) : nds.ARM7Write32(address, value);
}

template <typename T>
static const char* readLuaMemorySized(NDS& nds, u32 address, bool isArm7, u32& value)
{
    T sizedValue;
    if (isArm7 || !readLuaTcm(nds.ARM9, address, sizedValue))
    {
        // Reading some I/O registers has side effects (like popping the IPC FIFO), so they are off limits
        if ((address & 0xFF000000) == 0x04000000)
            return "can't read I/O register %s: reads can change the emulated state";

        sizedValue = busReadLua<T>(nds, address, !isArm7);
    }
    value = sizedValue;
    return nullptr;
}

template <typename T>
static const char* writeLuaMemorySized(NDS& nds, u32 address, bool isArm7, T value)
{
    if (isArm7 || !writeLuaTcm(nds, address, value))
        busWriteLua<T>(nds, address, value, !isArm7);
    return nullptr;
}

const char* MelonInstance::readLuaMemory(u32 address, int size, bool isArm7, u32& value)
{
    switch (size)
    {
        case 1:
            return readLuaMemorySized<u8>(*nds, address, isArm7, value);
        case 2:
            return readLuaMemorySized<u16>(*nds, address, isArm7, value);
        default:
            return readLuaMemorySized<u32>(*nds, address, isArm7, value);
    }
}

const char* MelonInstance::writeLuaMemory(u32 address, int size, bool isArm7, u32 value)
{
    switch (size)
    {
        case 1:
            return writeLuaMemorySized<u8>(*nds, address, isArm7, (u8) value);
        case 2:
            return writeLuaMemorySized<u16>(*nds, address, isArm7, (u16) value);
        default:
            return writeLuaMemorySized<u32>(*nds, address, isArm7, value);
    }
}

bool MelonInstance::saveLuaState(std::vector<u8>& data)
{
    // Like a player's save, with a buffer that grows as needed, keeping only the part the state uses
    Savestate state;
    if (state.Error)
        return false;

    if (!saveState(&state) || state.Error)
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to create a savestate for a Lua script\n");
        return false;
    }

    const u8* buffer = static_cast<const u8*>(state.Buffer());
    data.assign(buffer, buffer + state.Length());
    return true;
}

bool MelonInstance::loadLuaState(const std::vector<u8>& data)
{
    if (isPlayingWithOthers())
    {
        Platform::Log(Platform::LogLevel::Warn, "A script's state isn't loaded during multiplayer or online play\n");
        return false;
    }
    // Like a player load: backed up, restored on failure, run between frames; the const_cast is safe as reading never writes.
    Savestate state(const_cast<u8*>(data.data()), (u32) data.size(), false);
    if (!loadStateWithBackup(&state))
    {
        Platform::Log(Platform::LogLevel::Error, "Failed to load a Lua script's state\n");
        return false;
    }

    // The scripts are told by LuaEngine, which asked for the load
    return true;
}

bool MelonInstance::runLuaFrame()
{
    bool hasFrameRun = false;
    if (luaEngine.isActive())
    {
        isLuaInputActive = true;

        PackedTouch touch = PackedTouch::unpack(userTouch.load());
        LuaUserInput userInput = {
            .held = (~inputMask.load() & LuaKey::BUTTONS) | (touch.isDown ? LuaKey::TOUCH : 0),
            .touchX = touch.x,
            .touchY = touch.y,
        };
        LuaInputOverride inputOverride = luaEngine.runFrame(frame, userInput);
        hasFrameRun = true;

        // A script may have been switched off during the call, and if none is left the player's input is restored below
        if (luaEngine.isActive())
        {
            u32 held = (userInput.held & ~inputOverride.release) | inputOverride.press;
            nds->SetKeyMask(~held & LuaKey::BUTTONS);
            if (held & LuaKey::TOUCH)
            {
                if (inputOverride.hasTouchPosition)
                    nds->TouchScreen(inputOverride.touchX, inputOverride.touchY);
                else
                    nds->TouchScreen(userInput.touchX, userInput.touchY);
            }
            else
            {
                nds->ReleaseScreen();
            }
            return true;
        }
    }

    // No script left, so the UI thread applies the input again (its last changes may have been skipped while the flag was set)
    isLuaInputActive = false;
    nds->SetKeyMask(inputMask.load());
    PackedTouch touch = PackedTouch::unpack(userTouch.load());
    if (touch.isDown)
        nds->TouchScreen(touch.x, touch.y);
    else
        nds->ReleaseScreen();
    return hasFrameRun;
}

}
