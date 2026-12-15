#include <cstdio>
#include <type_traits>
#include "LuaEngineInternal.h"

using namespace melonDS;

namespace MelonDSAndroid
{

/** Raises [error], the host's text with %s where the address goes. */
static int raiseMemoryError(lua_State* L, const char* error, u32 address)
{
    char addressText[11];
    snprintf(addressText, sizeof(addressText), "0x%08X", (unsigned int) address);
    return luaL_error(L, error, addressText);
}

template <typename T, bool isSigned, bool isArm9>
int LuaMemoryApi::read(lua_State* L)
{
    u32 address = (u32) luaL_checkinteger(L, 1) & ~(u32) (sizeof(T) - 1);
    u32 value = 0;
    if (const char* error = getScript(L).engine->host->readLuaMemory(address, sizeof(T), !isArm9, value))
        return raiseMemoryError(L, error, address);

    if constexpr (isSigned)
        lua_pushinteger(L, (std::make_signed_t<T>) (T) value);
    else
        lua_pushinteger(L, (T) value);
    return 1;
}

template <typename T, bool isArm9>
int LuaMemoryApi::write(lua_State* L)
{
    u32 address = (u32) luaL_checkinteger(L, 1) & ~(u32) (sizeof(T) - 1);
    T value = (T) luaL_checkinteger(L, 2);
    if (const char* error = getScript(L).engine->host->writeLuaMemory(address, sizeof(T), !isArm9, value))
        return raiseMemoryError(L, error, address);
    return 0;
}

const luaL_Reg LuaMemoryApi::arm9Functions[] = {
    { "read8", read<u8, false, true> },
    { "read16", read<u16, false, true> },
    { "read32", read<u32, false, true> },
    { "read_s8", read<u8, true, true> },
    { "read_s16", read<u16, true, true> },
    { "read_s32", read<u32, true, true> },
    { "write8", write<u8, true> },
    { "write16", write<u16, true> },
    { "write32", write<u32, true> },
    { nullptr, nullptr },
};

const luaL_Reg LuaMemoryApi::arm7Functions[] = {
    { "read8", read<u8, false, false> },
    { "read16", read<u16, false, false> },
    { "read32", read<u32, false, false> },
    { "read_s8", read<u8, true, false> },
    { "read_s16", read<u16, true, false> },
    { "read_s32", read<u32, true, false> },
    { "write8", write<u8, false> },
    { "write16", write<u16, false> },
    { "write32", write<u32, false> },
    { nullptr, nullptr },
};

}
