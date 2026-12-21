#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include "LuaEngineInternal.h"

using namespace melonDS;

namespace MelonDSAndroid
{

// melon.screen.tilt_shift(): the largest blur radius in DS pixels, the most bilinear filtering can bridge.
static const lua_Number kMaxTiltShiftRadius = 12.0;
// melon.screen.tilt_shift(): the largest saturation and contrast multipliers
static const lua_Number kMaxTiltShiftBoost = 2.0;
// Strongest glow and widest radius in DS pixels; blur samples are 2 texels apart, the most bilinear filtering bridges.
static const lua_Number kMaxBloomStrength = 2.0;
static const lua_Number kMaxBloomRadius = 8.0;
// melon.screen.bloom(): how many times the rest of the glow the lights' can be
static const lua_Number kMaxBloomLightStrength = 4.0;
// Widest blur in DS pixels and how far outside the 256 x 192 view the focus can be, covering WideMelon's wings and margins.
static const lua_Number kMaxDepthOfFieldRadius = 12.0;
static const lua_Number kMinDepthOfFieldFocusX = -256.0;
static const lua_Number kMaxDepthOfFieldFocusX = 512.0;
static const lua_Number kMinDepthOfFieldFocusY = -192.0;
static const lua_Number kMaxDepthOfFieldFocusY = 384.0;
// melon.screen.shade(): the depth blur's radius in DS pixels, as many taps on each side of its passes
static const lua_Number kMinShadeRadius = 1.0;
static const lua_Number kMaxShadeRadius = 16.0;
// melon.screen.sun() caps: march reach (White's far plane is 1025), shader step bound, bias, blur tap bound, near distance.
static const lua_Number kMinSunLength = 1.0;
static const lua_Number kMaxSunLength = 1024.0;
static const lua_Number kMaxSunSteps = 128.0;
static const lua_Number kMaxSunBias = 64.0;
static const lua_Number kMaxSunSoftness = 8.0;
static const lua_Number kMaxSunNear = 1024.0;
// and its guard band in DS pixels, WideMelon's most margin rows
static const lua_Number kMaxSunGuard = 128.0;

int LuaEngine::luaScreenSetLayout(lua_State* L)
{
    LuaScript& script = getScript(L);
    // nil goes back to the player's layout
    if (lua_isnoneornil(L, 1))
    {
        if (!script.engine->isUnloading)
            script.layoutKey = std::string();
        return 0;
    }

    size_t keyLength;
    const char* key = luaL_checklstring(L, 1, &keyLength);
    std::string_view keyView(key, keyLength);
    bool isLayoutOption = false;
    for (const LuaOptionValue& option : script.source.options)
    {
        if (option.type == LuaOptionValue::Type::Layout && option.key == keyView)
        {
            isLayoutOption = true;
            break;
        }
    }
    // Option keys never hold a zero byte, so %s shows the whole key of any that could have matched
    if (!isLayoutOption)
        return luaL_error(L, "'%s' isn't one of this script's layout options (declare it with -- option: %s type=layout)", key, key);

    if (!script.engine->isUnloading)
        script.layoutKey = std::string(keyView);
    return 0;
}

/** Argument [argument] clamped to 0..[max], or an error if it is not a number. */
static float checkStrength(lua_State* L, int argument, lua_Number max)
{
    lua_Number value = luaL_checknumber(L, argument);
    if (std::isnan(value))
        luaL_argerror(L, argument, "number expected, got NaN");
    return (float) std::clamp<lua_Number>(value, 0.0, max);
}

/** The [name] field of the options table at [table] clamped to [min]..[max], or [defaultValue] if nil. */
static float getNumberOptionInRange(lua_State* L, int table, const char* name, float defaultValue, lua_Number min, lua_Number max)
{
    float result = defaultValue;
    if (lua_getfield(L, table, name) != LUA_TNIL)
    {
        int isNumber;
        lua_Number value = lua_tonumberx(L, -1, &isNumber);
        if (!isNumber || std::isnan(value))
            luaL_error(L, "%s must be a number", name);
        result = (float) std::clamp<lua_Number>(value, min, max);
    }
    lua_pop(L, 1);
    return result;
}

/** The [name] field of the options table at [table] clamped to 0..[max], or [defaultValue] if nil. */
static float getNumberOption(lua_State* L, int table, const char* name, float defaultValue, lua_Number max)
{
    return getNumberOptionInRange(L, table, name, defaultValue, 0.0, max);
}

/** The [name] field of the options table at [table], or [defaultValue] if nil. */
static bool getBooleanOption(lua_State* L, int table, const char* name, bool defaultValue)
{
    bool result = defaultValue;
    if (lua_getfield(L, table, name) != LUA_TNIL)
    {
        if (!lua_isboolean(L, -1))
            luaL_error(L, "%s must be a boolean", name);
        result = lua_toboolean(L, -1);
    }
    lua_pop(L, 1);
    return result;
}

/** The low 24 bits (RRGGBB) of the [name] field, so an ARGB color works, or [defaultValue] if nil. */
static u32 getColorOption(lua_State* L, int table, const char* name, u32 defaultValue)
{
    u32 result = defaultValue;
    if (lua_getfield(L, table, name) != LUA_TNIL)
    {
        int isInteger;
        lua_Integer value = lua_tointegerx(L, -1, &isInteger);
        if (!isInteger)
            luaL_error(L, "%s must be a whole number (0xRRGGBB)", name);
        result = (u32) value & 0xFFFFFF;
    }
    lua_pop(L, 1);
    return result;
}

int LuaEngine::luaScreenTiltShift(lua_State* L)
{
    LuaScript& script = getScript(L);
    LuaTiltShift tiltShift;
    tiltShift.top = checkStrength(L, 1, 1.0);
    tiltShift.bottom = checkStrength(L, 2, 1.0);
    if (!lua_isnoneornil(L, 3))
    {
        luaL_checktype(L, 3, LUA_TTABLE);
        tiltShift.center = getNumberOption(L, 3, "center", tiltShift.center, 1.0);
        tiltShift.width = getNumberOption(L, 3, "width", tiltShift.width, 1.0);
        tiltShift.radius = getNumberOption(L, 3, "radius", tiltShift.radius, kMaxTiltShiftRadius);
        tiltShift.saturation = getNumberOption(L, 3, "saturation", tiltShift.saturation, kMaxTiltShiftBoost);
        tiltShift.contrast = getNumberOption(L, 3, "contrast", tiltShift.contrast, kMaxTiltShiftBoost);
        tiltShift.color = getNumberOption(L, 3, "color", tiltShift.color, 1.0);
    }

    // Off is off whatever the options are, so going over them costs no events; it's off with neither a blur nor a color boost.
    float strongerBand = std::max(tiltShift.top, tiltShift.bottom);
    float colorStrength = tiltShift.color < 0.0f ? strongerBand : tiltShift.color;
    bool hasBlur = strongerBand > 0.0f && tiltShift.radius > 0.0f;
    bool hasColorBoost = colorStrength > 0.0f && (tiltShift.saturation != 1.0f || tiltShift.contrast != 1.0f);
    if (!hasBlur && !hasColorBoost)
        tiltShift = LuaTiltShift();

    if (!script.engine->isUnloading)
        script.tiltShift = tiltShift;
    return 0;
}

int LuaEngine::luaScreenBloom(lua_State* L)
{
    LuaScript& script = getScript(L);
    const LuaBloom defaults;
    float strength = checkStrength(L, 1, kMaxBloomStrength);
    float threshold = defaults.threshold;
    float radius = defaults.radius;
    bool onlyThreeD = defaults.onlyThreeD;
    bool lights = defaults.lights;
    float lightThreshold = defaults.lightThreshold;
    float lightStrength = defaults.lightStrength;
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        threshold = getNumberOption(L, 2, "threshold", threshold, 1.0);
        radius = getNumberOption(L, 2, "radius", radius, kMaxBloomRadius);
        onlyThreeD = getBooleanOption(L, 2, "only_3d", onlyThreeD);
        lights = getBooleanOption(L, 2, "lights", lights);
        lightThreshold = getNumberOption(L, 2, "light_threshold", lightThreshold, 1.0);
        lightStrength = getNumberOption(L, 2, "light_strength", lightStrength, kMaxBloomLightStrength);
    }
    // The lights' values only count while they're on, so going over them while they're off costs no events
    if (!lights)
    {
        lightThreshold = defaults.lightThreshold;
        lightStrength = defaults.lightStrength;
    }

    // A glow that draws nothing is the default part, so going over the options while it's off costs no events
    if (strength <= 0.0f || radius <= 0.0f)
    {
        strength = defaults.strength;
        threshold = defaults.threshold;
        radius = defaults.radius;
        onlyThreeD = defaults.onlyThreeD;
        lights = defaults.lights;
        lightThreshold = defaults.lightThreshold;
        lightStrength = defaults.lightStrength;
    }

    if (!script.engine->isUnloading)
    {
        script.bloom.strength = strength;
        script.bloom.threshold = threshold;
        script.bloom.radius = radius;
        script.bloom.onlyThreeD = onlyThreeD;
        script.bloom.lights = lights;
        script.bloom.lightThreshold = lightThreshold;
        script.bloom.lightStrength = lightStrength;
    }
    return 0;
}

int LuaEngine::luaScreenVignette(lua_State* L)
{
    LuaScript& script = getScript(L);
    const LuaBloom defaults;
    float vignette = checkStrength(L, 1, 1.0);
    float size = defaults.vignetteSize;
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        size = getNumberOption(L, 2, "size", size, 1.0);
    }

    // The same for the vignette's half
    if (vignette <= 0.0f)
    {
        vignette = defaults.vignette;
        size = defaults.vignetteSize;
    }

    if (!script.engine->isUnloading)
    {
        script.bloom.vignette = vignette;
        script.bloom.vignetteSize = size;
    }
    return 0;
}

int LuaEngine::luaScreenHaze(lua_State* L)
{
    LuaScript& script = getScript(L);
    const LuaBloom defaults;
    float haze = checkStrength(L, 1, 1.0);
    u32 color = defaults.hazeColor;
    float start = defaults.hazeStart;
    float falloff = defaults.hazeFalloff;
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        color = getColorOption(L, 2, "color", color);
        start = getNumberOption(L, 2, "start", start, 1.0);
        falloff = getNumberOption(L, 2, "falloff", falloff, 1.0);
    }

    // The same for the haze's part
    if (haze <= 0.0f)
    {
        haze = defaults.haze;
        color = defaults.hazeColor;
        start = defaults.hazeStart;
        falloff = defaults.hazeFalloff;
    }

    if (!script.engine->isUnloading)
    {
        script.bloom.haze = haze;
        script.bloom.hazeColor = color;
        script.bloom.hazeStart = start;
        script.bloom.hazeFalloff = falloff;
    }
    return 0;
}

int LuaEngine::luaScreenDepthOfField(lua_State* L)
{
    LuaScript& script = getScript(L);
    LuaDepthOfField depthOfField;
    depthOfField.strength = checkStrength(L, 1, 1.0);
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        depthOfField.radius = getNumberOption(L, 2, "radius", depthOfField.radius, kMaxDepthOfFieldRadius);
        depthOfField.focusX = getNumberOptionInRange(L, 2, "focus_x", depthOfField.focusX, kMinDepthOfFieldFocusX, kMaxDepthOfFieldFocusX);
        depthOfField.focusY = getNumberOptionInRange(L, 2, "focus_y", depthOfField.focusY, kMinDepthOfFieldFocusY, kMaxDepthOfFieldFocusY);
        // Absent, the focus is the depth at the focus point
        depthOfField.focusDepth = getNumberOption(L, 2, "focus_depth", depthOfField.focusDepth, 1.0);
        depthOfField.range = getNumberOption(L, 2, "range", depthOfField.range, 1.0);
        depthOfField.falloff = getNumberOption(L, 2, "falloff", depthOfField.falloff, 1.0);
    }

    // Off is off, whatever the options are, so going over them while it's off costs no events
    if (depthOfField.strength <= 0.0f || depthOfField.radius <= 0.0f)
        depthOfField = LuaDepthOfField();

    if (!script.engine->isUnloading)
        script.depthOfField = depthOfField;
    return 0;
}

int LuaEngine::luaScreenShade(lua_State* L)
{
    LuaScript& script = getScript(L);
    LuaShade shade;
    shade.strength = checkStrength(L, 1, 1.0);
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        shade.radius = getNumberOptionInRange(L, 2, "radius", shade.radius, kMinShadeRadius, kMaxShadeRadius);
        shade.range = getNumberOption(L, 2, "range", shade.range, 1.0);
        shade.color = getColorOption(L, 2, "color", shade.color);
    }

    // Off is off, whatever the options are, so going over them while it's off costs no events
    if (shade.strength <= 0.0f)
        shade = LuaShade();

    if (!script.engine->isUnloading)
        script.shade = shade;
    return 0;
}

/** The [name] field as a normalized three-number direction, or [defaultValue] if nil; anything else is an error. */
static std::array<float, 3> getDirectionOption(lua_State* L, int table, const char* name, const std::array<float, 3>& defaultValue)
{
    std::array<float, 3> result = defaultValue;
    if (lua_getfield(L, table, name) != LUA_TNIL)
    {
        if (!lua_istable(L, -1))
            luaL_error(L, "%s must be a table of three numbers", name);
        lua_Number vector[3];
        for (int i = 0; i < 3; i++)
        {
            lua_rawgeti(L, -1, i + 1);
            int isNumber;
            vector[i] = lua_tonumberx(L, -1, &isNumber);
            if (!isNumber || !std::isfinite(vector[i]))
                luaL_error(L, "%s must be a table of three numbers", name);
            lua_pop(L, 1);
        }
        lua_Number length = std::sqrt(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
        if (!(length > 1e-6) || !std::isfinite(length))
            luaL_error(L, "%s must not be zero", name);
        for (int i = 0; i < 3; i++)
            result[i] = (float) (vector[i] / length);
    }
    lua_pop(L, 1);
    return result;
}

int LuaEngine::luaScreenSun(lua_State* L)
{
    LuaScript& script = getScript(L);
    LuaSun sun;
    sun.strength = checkStrength(L, 1, 1.0);
    if (!lua_isnoneornil(L, 2))
    {
        luaL_checktype(L, 2, LUA_TTABLE);
        sun.direction = getDirectionOption(L, 2, "direction", sun.direction);
        sun.up = getDirectionOption(L, 2, "up", sun.up);
        sun.length = getNumberOptionInRange(L, 2, "length", sun.length, kMinSunLength, kMaxSunLength);
        sun.steps = (int) std::lround(getNumberOptionInRange(L, 2, "steps", (float) sun.steps, 1.0, kMaxSunSteps));
        sun.bias = getNumberOption(L, 2, "bias", sun.bias, kMaxSunBias);
        sun.softness = getNumberOption(L, 2, "softness", sun.softness, kMaxSunSoftness);
        sun.color = getColorOption(L, 2, "color", sun.color);
        sun.nearLimit = getNumberOption(L, 2, "near", sun.nearLimit, kMaxSunNear);
        sun.guard = (int) std::lround(getNumberOption(L, 2, "guard", (float) sun.guard, kMaxSunGuard));
    }

    // Off is off, whatever the options are, so going over them while it's off costs no events
    if (sun.strength <= 0.0f)
        sun = LuaSun();

    if (!script.engine->isUnloading)
        script.sun = sun;
    return 0;
}

}
