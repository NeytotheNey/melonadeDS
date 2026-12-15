#include "LuaEngineInternal.h"

namespace MelonDSAndroid
{

int LuaGameApi::state(lua_State* L)
{
    // Asking switches the per-frame read on for the rest of the game; nil for a game the field read doesn't know
    const char* name = getScript(L).engine->host->getLuaScene();
    if (name)
        lua_pushstring(L, name);
    else
        lua_pushnil(L);
    return 1;
}

}
