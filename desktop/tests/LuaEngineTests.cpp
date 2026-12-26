// The app's LuaEngine against a fake LuaHost: game info, memory calls and script states reach the host, and its errors reach the script
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "Platform.h"
#include "Test.h"
#include "scripting/LuaEngine.h"

using namespace MelonDSAndroid;
using melonDS::u32;
using melonDS::u8;

namespace Tests
{

struct MemoryCall
{
    u32 address;
    int size;
    bool isArm7;
    u32 value;
};

class FakeHost : public LuaHost
{
public:
    System system = System::Ds;
    // Little-endian bytes the reads return, from address 0
    u8 memory[0x100] = {};
    const char* error = nullptr;
    // What melon.game.state() returns
    const char* scene = nullptr;
    std::vector<MemoryCall> reads;
    std::vector<MemoryCall> writes;
    int saves = 0;
    // The frames the game's save still takes, one less at each question
    int savingFrames = 0;
    std::vector<std::vector<u8>> loads;

    System getLuaSystem() const override { return system; }

    void getLuaGameInfo(std::string& code, std::string& title) override
    {
        code = "ABCE";
        title = "FAKE TITLE";
    }

    const char* getLuaScene() override { return scene; }

    const char* readLuaMemory(u32 address, int size, bool isArm7, u32& value) override
    {
        reads.push_back({address, size, isArm7, 0});
        if (error)
            return error;
        // Bits above the size stay dirty, so a read that does not narrow the value shows them
        value = 0xA5A5A5A5;
        memcpy(&value, &memory[address & 0xFF], size);
        return nullptr;
    }

    const char* writeLuaMemory(u32 address, int size, bool isArm7, u32 value) override
    {
        writes.push_back({address, size, isArm7, value});
        return error;
    }

    bool saveLuaState(std::vector<u8>& data) override
    {
        saves++;
        data = {1, 2, 3};
        return true;
    }

    bool loadLuaState(const std::vector<u8>& data) override
    {
        loads.push_back(data);
        return true;
    }

    bool isSaving() override { return savingFrames > 0 && savingFrames-- > 0; }
};

// Keeps the error of the script that stopped; every other event is ignored
class FakeMessenger : public MelonEventMessenger
{
public:
    std::string stopError;

    void onLuaScriptStopped(int scriptId, const std::string& error) override { stopError = error; }
    void onRumbleStart(int durationMs) override {}
    void onRumbleStop() override {}
    void onEmulatorStop(melonDS::Platform::StopReason reason) override {}
    void onVulkanFailed(bool wasRunning, bool isOpenGlUsed) override {}
    void onAchievementPrimed(long achievementId) override {}
    void onAchievementTriggered(long achievementId) override {}
    void onAchievementUnprimed(long achievementId) override {}
    void onAchievementProgressUpdated(long achievementId, unsigned int current, unsigned int target, std::string progress) override {}
    void onLeaderboardAttemptStarted(long leaderboardId) override {}
    void onLeaderboardAttemptUpdated(long leaderboardId, std::string formattedValue) override {}
    void onLeaderboardAttemptCanceled(long leaderboardId) override {}
    void onLeaderboardAttemptCompleted(long leaderboardId, int value, std::string formattedValue) override {}
    void onLuaSwapScreens(int scriptId, bool swapped) override {}
    void onLuaShowControls(int scriptId, bool visible) override {}
    void onLuaFastForward(int scriptId, bool enabled) override {}
    void onLuaSetLayout(int scriptId, const std::string& optionKey) override {}
    void onLuaTiltShift(int scriptId, float top, float bottom, float center, float width, float radius, float saturation, float contrast,
        float color) override {}
    void onLuaBloom(int scriptId, float strength, float threshold, float radius, float vignette, float vignetteSize, bool onlyThreeD,
        float haze, int hazeColor, float hazeStart, float hazeFalloff, bool lights, float lightThreshold, float lightStrength) override {}
    void onLuaDepthOfField(int scriptId, float strength, float radius, float focusX, float focusY, float focusDepth, float range,
        float falloff) override {}
    void onLuaShade(int scriptId, float strength, float radius, float range, int color) override {}
    void onLuaSun(int scriptId, float strength, const std::array<float, 3>& direction, const std::array<float, 3>& up, float length,
        int steps, float bias, float softness, int color, float nearLimit) override {}
    void onLuaWideCamera(int scriptId, float zoom, bool hasPan, float pan, bool holdNative, bool hasPanY, float panY) override {}
    void onLuaStateLoaded() override {}
    void onLuaStorageSaved() override {}
};

static std::string Show(const std::string& text)
{
    return "\"" + text + "\"";
}

// Runs [source] for [frames] frames on [host] and returns the first line of the error that stopped it, which the scripts use to report
static std::string Run(FakeHost& host, const char* source, int frames = 0)
{
    LuaScriptSource script;
    script.name = "test.lua";
    script.source = source;
    std::vector<LuaScriptSource> scripts;
    scripts.push_back(std::move(script));

    auto messenger = std::make_shared<FakeMessenger>();
    LuaEngine engine;
    engine.setScripts(std::move(scripts), std::make_shared<LuaFolderContent>(), true);
    engine.start(&host, messenger);
    for (int frame = 1; frame <= frames; frame++)
    {
        engine.runFrame(frame, LuaUserInput {});
        engine.endFrame();
    }
    engine.stop();
    return messenger->stopError.substr(0, messenger->stopError.find('\n'));
}

TEST(LuaEngine, gameInfoComesFromTheHost)
{
    FakeHost host;
    CHECK_EQ(std::string("ABCE|FAKE TITLE|ds"),
        Run(host, "function on_load(code) error(code .. '|' .. melon.game.title() .. '|' .. melon.game.system(), 0) end"));
    CHECK_EQ(std::string("ABCE"), Run(host, "error(melon.game.code(), 0)"));

    host.system = LuaHost::System::Gba;
    CHECK_EQ(std::string("gba"), Run(host, "error(melon.game.system(), 0)"));
}

TEST(LuaEngine, sceneComesFromTheHost)
{
    FakeHost host;
    host.scene = "battle";
    CHECK_EQ(std::string("battle"), Run(host, "error(melon.game.state(), 0)"));

    host.scene = nullptr;
    CHECK_EQ(std::string("nil"), Run(host, "error(tostring(melon.game.state()), 0)"));
}

TEST(LuaEngine, readsReturnTheHostBytes)
{
    FakeHost host;
    // Each width reads a different value at 0x14, and every one has its high bit set
    const u8 bytes[] = {0x78, 0x56, 0x34, 0x12, 0x80, 0x90, 0xA0, 0xF0};
    memcpy(&host.memory[0x10], bytes, sizeof(bytes));

    CHECK_EQ(std::string("120 22136 305419896 -128 -28544 -257912704 128 36992 4037054592"),
        Run(host, "local m = melon.mem error(string.format('%d %d %d %d %d %d %d %d %d', m.read8(0x10), m.read16(0x10), m.read32(0x10), "
                  "m.read_s8(0x14), m.read_s16(0x14), m.read_s32(0x14), m.read8(0x14), m.read16(0x14), m.read32(0x14)), 0)"));
    const int sizes[] = {1, 2, 4, 1, 2, 4, 1, 2, 4};
    CHECK_EQ(9, (int) host.reads.size());
    for (int i = 0; i < 9; i++)
        CHECK_EQ(sizes[i], host.reads[i].size);
    CHECK(!host.reads[0].isArm7);
}

TEST(LuaEngine, addressesAreAlignedBeforeTheHostSeesThem)
{
    FakeHost host;
    Run(host, "melon.mem.read32(0x02000103) melon.mem.read16(0x02000103) melon.mem.read8(0x02000103) melon.mem.write32(0x02000107, 5)");

    CHECK_EQ(3, (int) host.reads.size());
    CHECK_EQ(0x02000100, (int) host.reads[0].address);
    CHECK_EQ(0x02000102, (int) host.reads[1].address);
    CHECK_EQ(0x02000103, (int) host.reads[2].address);
    CHECK_EQ(1, (int) host.writes.size());
    CHECK_EQ(0x02000104, (int) host.writes[0].address);
}

TEST(LuaEngine, writesPassTheSizedValue)
{
    FakeHost host;
    Run(host, "melon.mem.write8(0x20, 0x1234) melon.mem.write16(0x20, 0x12345) melon.mem.write32(0x20, -1)");

    CHECK_EQ(3, (int) host.writes.size());
    CHECK_EQ(0x34, (int) host.writes[0].value);
    CHECK_EQ(1, host.writes[0].size);
    CHECK_EQ(0x2345, (int) host.writes[1].value);
    CHECK_EQ(2, host.writes[1].size);
    CHECK(host.writes[2].value == 0xFFFFFFFF);
    CHECK_EQ(4, host.writes[2].size);
}

TEST(LuaEngine, hostErrorsBecomeLuaErrors)
{
    FakeHost host;
    host.error = "can't touch %s here";

    CHECK_EQ(std::string("false can't touch 0x00000100 here"),
        Run(host, "local ok, e = pcall(melon.mem.read32, 0x101) error(tostring(ok) .. ' ' .. e, 0)"));
    CHECK_EQ(std::string("false can't touch 0x00000040 here"),
        Run(host, "local ok, e = pcall(melon.mem.arm7.write16, 0x41, 1) error(tostring(ok) .. ' ' .. e, 0)"));
}

TEST(LuaEngine, arm7CallsTellTheHost)
{
    FakeHost host;
    Run(host, "melon.mem.arm7.read16(0x30) melon.mem.arm7.write8(0x30, 1) melon.mem.read16(0x30) melon.mem.write8(0x30, 1)");

    CHECK_EQ(2, (int) host.reads.size());
    CHECK(host.reads[0].isArm7);
    CHECK(!host.reads[1].isArm7);
    CHECK_EQ(2, (int) host.writes.size());
    CHECK(host.writes[0].isArm7);
    CHECK(!host.writes[1].isArm7);
}

TEST(LuaEngine, stateSaveAndLoadReachTheHost)
{
    FakeHost host;
    std::string result = Run(host,
        "local loaded = 0 "
        "function on_state_loaded() loaded = loaded + 1 end "
        "function on_frame() "
        "  if melon.frame() == 1 then assert(melon.state.save(2)) assert(melon.state.load(2)) end "
        "  if melon.frame() == 2 then error('loaded ' .. loaded, 0) end "
        "end",
        2);

    CHECK_EQ(std::string("loaded 1"), result);
    CHECK_EQ(1, host.saves);
    CHECK_EQ(1, (int) host.loads.size());
    CHECK(host.loads[0] == std::vector<u8>({1, 2, 3}));
}

TEST(LuaEngine, aStateLoadWaitsForTheGamesSave)
{
    FakeHost host;
    host.savingFrames = 3;
    std::string result = Run(host,
        "function on_state_loaded() error('loaded before frame ' .. melon.frame(), 0) end "
        "function on_frame() "
        "  if melon.frame() == 1 then assert(melon.state.save(2)) assert(melon.state.load(2)) end "
        "end",
        10);

    CHECK_EQ(std::string("loaded before frame 5"), result);
    CHECK_EQ(1, (int) host.loads.size());
}

TEST(LuaEngine, aStoppedScriptDropsItsWaitingStateLoad)
{
    FakeHost host;
    host.savingFrames = 3;
    std::string result = Run(host,
        "function on_frame() "
        "  if melon.frame() == 1 then assert(melon.state.save(2)) assert(melon.state.load(2)) end "
        "  if melon.frame() == 2 then error('stopped', 0) end "
        "end",
        10);

    CHECK_EQ(std::string("stopped"), result);
    CHECK(host.loads.empty());
}

// The calls a GBA game cannot have, which are nil there and present on the DS
static const char* const kDsOnlyCalls =
    "local calls = { gpu = melon.gpu, wide = melon.wide, arm7 = melon.mem.arm7, swap = melon.screen.swap, "
    "  tilt_shift = melon.screen.tilt_shift, bloom = melon.screen.bloom, vignette = melon.screen.vignette, "
    "  haze = melon.screen.haze, depth_of_field = melon.screen.depth_of_field, shade = melon.screen.shade, "
    "  sun = melon.screen.sun, touch = melon.input.touch, set_touch = melon.input.set_touch, "
    "  clear_touch = melon.input.clear_touch, X = melon.KEY.X, Y = melon.KEY.Y, TOUCH = melon.KEY.TOUCH } "
    "local names = { 'gpu', 'wide', 'arm7', 'swap', 'tilt_shift', 'bloom', 'vignette', 'haze', 'depth_of_field', "
    "  'shade', 'sun', 'touch', 'set_touch', 'clear_touch', 'X', 'Y', 'TOUCH' } "
    "local present = 0 "
    "for _, name in ipairs(names) do if calls[name] ~= nil then present = present + 1 end end ";

TEST(LuaEngine, aGbaHostHasNoDsOnlyCalls)
{
    FakeHost host;
    host.system = LuaHost::System::Gba;
    CHECK_EQ(std::string("0 gba"), Run(host, (std::string(kDsOnlyCalls) + "error(present .. ' ' .. melon.game.system(), 0)").c_str()));
}

TEST(LuaEngine, aDsHostHasEveryCall)
{
    FakeHost host;
    CHECK_EQ(std::string("17"), Run(host, (std::string(kDsOnlyCalls) + "error(tostring(present), 0)").c_str()));
}

TEST(LuaEngine, aGbaHostKeepsTheSharedCalls)
{
    FakeHost host;
    host.system = LuaHost::System::Gba;
    CHECK_EQ(std::string("function function function function 512 10"),
        Run(host, "local n = 0 for _ in pairs(melon.KEY) do n = n + 1 end "
                  "error(table.concat({ type(melon.screen.set_layout), type(melon.screen.show_controls), type(melon.input.held), "
                  "type(melon.mem.read32), melon.KEY.L, n }, ' '), 0)"));
}

TEST(LuaEngine, aGbaHostDrawsOnTheTopScreenOnly)
{
    FakeHost host;
    host.system = LuaHost::System::Gba;
    CHECK_EQ(std::string("top true bottom false"),
        Run(host,
            "function on_frame() "
            "  local top = pcall(melon.draw.rect, 'top', 0, 0, 4, 4, 0xFFFFFFFF) "
            "  local ok, e = pcall(melon.draw.rect, 'bottom', 0, 0, 4, 4, 0xFFFFFFFF) "
            "  assert(e:find('this game has one screen', 1, true), e) "
            "  error('top ' .. tostring(top) .. ' bottom ' .. tostring(ok), 0) "
            "end",
            1));

    host.system = LuaHost::System::Ds;
    CHECK_EQ(std::string("true"),
        Run(host, "function on_frame() error(tostring(pcall(melon.draw.rect, 'bottom', 0, 0, 4, 4, 0xFFFFFFFF)), 0) end", 1));
}

}
