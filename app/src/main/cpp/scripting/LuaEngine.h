#ifndef LUAENGINE_H
#define LUAENGINE_H

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>
#include "LuaDraw.h"
#include "LuaStorage.h"
#include "MelonEventMessenger.h"

// From lua.h, which is only included by LuaEngine.cpp
struct lua_State;
typedef int (*lua_CFunction)(lua_State* L);

// From GPU3D.h, which only LuaEngine.cpp needs
namespace melonDS { struct SunShadows; }

namespace MelonDSAndroid
{

/** A value of a script option (melon.options), already checked against its declaration by the app. */
struct LuaOptionValue
{
    enum class Type
    {
        Boolean,
        Integer,
        Number,
        String,
        // A layout the player picked (or "Don't change"), which melon.screen.set_layout() names by its key; scripts only see [boolean]
        Layout,
    };

    std::string key;
    Type type = Type::Boolean;
    bool boolean = false;
    int64_t integer = 0;
    double number = 0.0;
    std::string string;
};

struct LuaScriptSource
{
    std::string name;
    std::string source;
    // The script's saved melon.storage blob (see LuaStorage::decodeBlob()), empty if it has none and dropped once decoded
    std::string savedData;
    // Where the app keeps the script's data, sent back with each snapshot; empty means storage isn't saved
    std::string dataGameKey;
    std::vector<LuaOptionValue> options;
};

/** What scripts use from their folder (require() modules, melon.image images); read once, shared by every state. */
struct LuaFolderContent
{
    struct Module
    {
        // In the folder, like "lib/util.lua"
        std::string path;
        std::optional<std::string> source;
        std::string leftOutReason;
    };

    struct Image
    {
        int width = 0;
        int height = 0;
        // 0xAARRGGBB, premultiplied, empty when left out
        std::vector<melonDS::u32> pixels;
        std::string leftOutReason;
    };

    std::unordered_map<std::string, Module> modules;
    std::unordered_map<std::string, Image> images;
};

/** Buttons as scripts see them: DS key mask bits (A = bit 0 to Y = bit 11) plus TOUCH; a set bit is pressed. */
namespace LuaKey
{
constexpr melonDS::u32 BUTTONS = 0xFFF;
constexpr melonDS::u32 TOUCH = 1 << 12;
}

/** The player's input before the scripts change it, [held] in LuaKey bits. */
struct LuaUserInput
{
    melonDS::u32 held = 0;
    melonDS::u16 touchX = 0;
    melonDS::u16 touchY = 0;
};

/** What scripts want for the next frame: final buttons are (held & ~release) | press, in LuaKey bits. */
struct LuaInputOverride
{
    melonDS::u32 press = 0;
    melonDS::u32 release = 0;
    bool hasTouchPosition = false;
    melonDS::u16 touchX = 0;
    melonDS::u16 touchY = 0;
};

/** The emulator core the scripts run on, so LuaEngine never touches the console; every call is on the emulator thread, between frames. */
class LuaHost
{
public:
    enum class System
    {
        Ds,
        Gba,
    };

    virtual ~LuaHost() = default;
    virtual System getLuaSystem() const = 0;
    /** The game's code and title from its header; LuaEngine asks once, in start(). */
    virtual void getLuaGameInfo(std::string& code, std::string& title) = 0;
    /** The name melon.game.state() returns, or null for a game the app doesn't know. */
    virtual const char* getLuaScene() = 0;
    /** [size] is 1, 2 or 4 and [address] is aligned to it; null on success, else the error text with %s where the address goes. */
    virtual const char* readLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32& value) = 0;
    /** Writes the low [size] bytes of [value]; the result is as for [readLuaMemory]. */
    virtual const char* writeLuaMemory(melonDS::u32 address, int size, bool isArm7, melonDS::u32 value) = 0;
    /** Saves the whole state into [data]; returns false and leaves [data] unchanged on failure. */
    virtual bool saveLuaState(std::vector<melonDS::u8>& data) = 0;
    /** Loads a state [saveLuaState] made, going back to a backup of the current state if the load fails. */
    virtual bool loadLuaState(const std::vector<melonDS::u8>& data) = 0;
    /** EmulatorCore::isSaving(), which the cores override for both. */
    virtual bool isSaving() = 0;
};

struct LuaScript;

/** Runs the game's Lua scripts, one sandboxed state per script, all on the emulator thread except the any-thread calls listed here. */
class LuaEngine
{
public:
    LuaEngine();
    ~LuaEngine();

    /** [areStateLoadsAllowed] is false when savestates cannot be loaded (RetroAchievements hardcore), so melon.state.load() refuses. */
    void setScripts(std::vector<LuaScriptSource> scripts, std::shared_ptr<const LuaFolderContent> folderContent, bool areStateLoadsAllowed);
    /** Loads the scripts from [setScripts] and calls on_load(game); [host] must outlive them. */
    void start(LuaHost* host, std::shared_ptr<MelonEventMessenger> eventMessenger);
    /** Whether any script is running, or the player switched one since the last frame. */
    bool isActive() const { return activeScriptCount > 0 || isScriptSwitchPending.load(std::memory_order_relaxed); }
    /** Whether any script is running, without a switch that is still pending; emulator thread only. */
    bool isAnyScriptRunning() const { return activeScriptCount > 0; }
    /** Reloads scripts after a reset, calls on_state_loaded() and on_frame(), and returns the input changes for the next frame. */
    LuaInputOverride runFrame(int frame, const LuaUserInput& userInput);
    /** Calls on_frame_end() and draws into [getOverlay]; must follow every [runFrame], so last drawings go away. */
    void endFrame();
    /** Calls on_unload() and closes every script. */
    void stop();

    /** Calls on_state_loaded() before the next frame. */
    void notifyStateLoaded() { isStateLoadPending.store(true, std::memory_order_relaxed); }
    /** Reloads the running scripts before the next frame. */
    void notifyReset() { isResetPending.store(true, std::memory_order_relaxed); }
    /** Switches a script off at the player's request: on_unload() runs and the app is not told. */
    void disableScript(int id);
    /** Switches a stopped script back on at the player's request, like a reset reload. */
    void enableScript(int id);
    /** Restarts or starts a script with new option values: on_unload() if running, then fresh state, main chunk, on_load(game). */
    void restartScript(int id, std::vector<LuaOptionValue> options);
    /** Snapshots storage of every changed script when the emulator thread parks for a pause. */
    void flushStorage();
    /** Controller sticks from the app, -1 to 1 (down and right positive). */
    void updateSticks(float leftX, float leftY, float rightX, float rightY);
    /** The WideMelon camera's window as melon.wide.camera() returns it: x and y offset from center in DS pixels, zoom (1 = native). */
    void updateWideCamera(float x, float zoom, float y);
    /** What the scripts drew for the frame [endFrame] was last called for; empty while no script runs. */
    const LuaOverlay& getOverlay() const { return overlay; }
    /** Whether a running script's depth effects are on as the app was last told, so frames keep their depth; emulator thread only. */
    bool wantsDepth() const;
    /** Sun shadows of the script that asked last, for the OpenGL and Vulkan renderers; off while none asks; emulator thread only. */
    melonDS::SunShadows sunShadows() const;
    /** The guard band of the same request in DS pixels, or none while no sun is on; emulator thread only. */
    std::optional<int> sunGuard() const;
    /** Texture hashes from the script that last changed its non-empty list (hide_textures); emulator thread only. */
    const std::vector<melonDS::u32>& hiddenTextures() const;
    /** Same for light textures (light_textures), whose polygons are flagged in the depth; emulator thread only. */
    const std::vector<melonDS::u32>& lightTextures() const;
    /** Same for UI textures (ui_textures), whose polygons are handed over as 2D on top; emulator thread only. */
    const std::vector<melonDS::u32>& uiTextures() const;
    /** Same for focus textures (focus_textures), whose biggest polygon the depth of field focuses on; emulator thread only. */
    const std::vector<melonDS::u32>& focusTextures() const;

private:
    // The API files (LuaEngineInternal.h) read the engine's state through the running script's LuaScript::engine
    friend struct LuaMemoryApi;
    friend struct LuaDrawApi;
    friend struct LuaFolderApi;
    friend struct LuaStateApi;
    friend struct LuaWideApi;
    friend struct LuaGameApi;

    // From disableScript(), enableScript() and restartScript(), applied in the order they were asked for
    struct ScriptSwitch
    {
        enum class Action
        {
            Disable,
            Enable,
            Restart,
        };

        int id;
        Action action;
        // For Restart
        std::vector<LuaOptionValue> options;
    };

    bool loadScript(LuaScript& script);
    // The running script whose sun shadows are on and were asked for last, or null
    const LuaScript* findNewestSun() const;
    void reloadScripts();
    void queueScriptSwitch(int id, ScriptSwitch::Action action, std::vector<LuaOptionValue> options = {});
    void applyPendingScriptSwitches();
    bool callCallback(LuaScript& script, const char* name, const char* argument, int instructionLimit);
    bool runProtected(LuaScript& script, lua_CFunction function, void* data, int instructionLimit);
    void sendRequests(LuaScript& script);
    void switchOff(LuaScript& script, const std::string& error);
    void closeScript(LuaScript& script);
    void saveStorage(LuaScript& script);
    void freeStateSlots(LuaScript& script);
    void runPendingStateLoad();
    void rasterizeOverlay();

    static int setupScript(lua_State* L);
    static int runCallback(lua_State* L);

    // melon.game, melon.input, melon.screen, melon.emu and melon.log, the parts of the module not in the Lua*Api.cpp files
    static int luaGameCode(lua_State* L);
    static int luaGameTitle(lua_State* L);
    static int luaGameSystem(lua_State* L);
    static int luaFrame(lua_State* L);
    static int luaLog(lua_State* L);
    static int luaInputHeld(lua_State* L);
    static int luaInputPress(lua_State* L);
    static int luaInputRelease(lua_State* L);
    static int luaInputTouch(lua_State* L);
    static int luaInputSetTouch(lua_State* L);
    static int luaInputClearTouch(lua_State* L);
    static int luaInputStick(lua_State* L);
    // melon.screen.swap(), melon.screen.show_controls() and melon.emu.fast_forward(): a boolean request to the app, in [request]
    template <std::optional<bool> LuaScript::* request> static int luaSetBoolRequest(lua_State* L);
    static int luaScreenSetLayout(lua_State* L);
    static int luaScreenTiltShift(lua_State* L);
    static int luaScreenBloom(lua_State* L);
    static int luaScreenVignette(lua_State* L);
    static int luaScreenHaze(lua_State* L);
    static int luaScreenDepthOfField(lua_State* L);
    static int luaScreenShade(lua_State* L);
    static int luaScreenSun(lua_State* L);
    // melon.gpu
    static int luaGpuHideTextures(lua_State* L);
    static int luaGpuLightTextures(lua_State* L);
    static int luaGpuUiTextures(lua_State* L);
    static int luaGpuFocusTextures(lua_State* L);
    // Shared by the four texture-hash calls: reads list [list] from argument 1, stamps it from [requests] on a change to non-empty.
    static int setTextureList(lua_State* L, const char* name, size_t maxHashes, std::vector<melonDS::u32> LuaScript::* list,
                              unsigned int LuaScript::* order, unsigned int LuaEngine::* requests);
    // The running script's non-empty [list] with the highest [order], or an empty list
    const std::vector<melonDS::u32>& newestTextureList(std::vector<melonDS::u32> LuaScript::* list, unsigned int LuaScript::* order) const;

    std::vector<LuaScriptSource> pendingScripts;
    // Outlives every script's state, which may point into its images
    std::shared_ptr<const LuaFolderContent> folderContent;
    std::vector<std::unique_ptr<LuaScript>> scripts;
    int activeScriptCount = 0;
    // The sun shadow requests sent so far, which orders them (LuaScript::sentSunOrder)
    unsigned int sentSunRequests = 0;
    // The hidden texture lists set so far, which orders them the same way (LuaScript::hiddenTexturesOrder)
    unsigned int hiddenTextureRequests = 0;
    // And the light texture lists (LuaScript::lightTexturesOrder)
    unsigned int lightTextureRequests = 0;
    // And the UI texture lists (LuaScript::uiTexturesOrder)
    unsigned int uiTextureRequests = 0;
    // And the focus texture lists (LuaScript::focusTexturesOrder)
    unsigned int focusTextureRequests = 0;
    // Set while on_unload() runs: requests to the app are ignored, and errors are only logged
    bool isUnloading = false;
    // Set while on_frame() or on_frame_end() runs, the only callbacks whose draw calls are recorded
    bool isDrawingAllowed = false;
    LuaOverlay overlay;

    LuaHost* host = nullptr;
    std::shared_ptr<MelonEventMessenger> eventMessenger;
    bool areStateLoadsAllowed = true;
    // Bytes held by every script's state slots together, capped at kMaxStateSlotMemory
    size_t stateSlotMemory = 0;
    // The load melon.state.load() queued, run once every script's on_frame() has run (the last one asked for wins), or -1
    int pendingStateLoadScript = -1;
    int pendingStateLoadSlot = 0;
    // A script's load ran, so on_state_loaded() is due before the next on_frame()
    bool isScriptStateLoaded = false;
    // Counts runFrame() calls for the save cooldown, since melon.frame() can stand still or go back (rewind)
    int64_t framePass = 0;
    std::string gameCode;
    std::string gameTitle;
    int currentFrame = 0;
    LuaUserInput currentUserInput;
    // Frames since changed storage was last snapshotted on a timer
    int framesSinceStorageSave = 0;

    std::atomic_bool isStateLoadPending = false;
    std::atomic_bool isResetPending = false;
    std::mutex pendingScriptSwitchMutex;
    std::vector<ScriptSwitch> pendingScriptSwitches;
    std::atomic_bool isScriptSwitchPending = false;
    std::atomic<float> sticks[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    // updateWideCamera()'s x, zoom and y
    std::atomic<float> wideCamera[3] = { 0.0f, 1.0f, 0.0f };
};

}

#endif //LUAENGINE_H
