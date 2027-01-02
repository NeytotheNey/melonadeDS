// RomModsConfigDtoTest.kt's Lua script cases, case for case, over RomConfig's mods.luaScripts rows, plus what the JSON reading drops
#include <string>

#include "LuaScriptTestText.h"
#include "RomConfig.h"
#include "Test.h"

using namespace Frontend;

namespace Tests
{

static RomConfig WithScripts(const std::string& json)
{
    return RomConfig::FromFields({{"mods.luaScripts", json}});
}

TEST(RomConfig, oldConfigsLoadWithNoOptions)
{
    RomConfig config = WithScripts(R"([{"fileName":"aim.lua","enabled":true}])");

    CHECK(config.LuaScripts == std::vector<RomLuaScript>({{"aim.lua", true, {}}}));
}

TEST(RomConfig, optionsSurviveSavingAndLoading)
{
    RomConfig config = WithScripts(R"([{"fileName":"aim.lua","enabled":false,"options":{"speed":"7","bad":null}}])");
    CHECK(config.LuaScripts == std::vector<RomLuaScript>({{"aim.lua", false, {{"speed", "7"}}}}));

    config.LuaScriptFolder = "D:\\Mods\\aim";
    RomConfig reloaded = RomConfig::FromFields(config.ToFields());
    CHECK(reloaded == config);
}

// not in the Kotlin: entries Gson would leave null are dropped, and a number or boolean option reads as its text
TEST(RomConfig, unreadableScriptEntriesAreDropped)
{
    RomConfig config = WithScripts(R"([null,{"enabled":true},{"fileName":"a.lua","options":{"n":3,"t":true}}])");
    CHECK(config.LuaScripts == std::vector<RomLuaScript>({{"a.lua", false, {{"n", "3"}, {"t", "true"}}}}));

    CHECK(WithScripts("[{").LuaScripts.empty());
    CHECK(WithScripts(std::string(100, '[') + std::string(100, ']')).LuaScripts.empty());
    // a bracket inside a string doesn't count as nesting
    std::vector<RomLuaScript> bracketed = WithScripts(R"([{"fileName":"[[[[[[[[[.lua"}])").LuaScripts;
    CHECK(bracketed.size() == 1);
    CHECK_SAME(std::string("[[[[[[[[[.lua"), bracketed[0].FileName);
}

// the app's enum names (RuntimeMicSource, RomGbaSlotConfigDto.Type) and wideOff
TEST(RomConfig, micMotionPaksAndWideOffSurviveSavingAndLoading)
{
    using Mic = RomConfig::MicSource;
    using Slot = RomConfig::GbaSlot;
    for (const auto& [mic, micText] : {std::pair(Mic::None, "NONE"), std::pair(Mic::Blow, "BLOW"), std::pair(Mic::Device, "DEVICE")})
    {
        for (const auto& [slot, slotText] : {std::pair(Slot::MotionPakHomebrew, "MotionPakHomebrew"), std::pair(Slot::MotionPakRetail, "MotionPakRetail")})
        {
            RomConfig config;
            config.Mic = mic;
            config.Gba = slot;
            config.WideOff = true;
            CHECK(!config.IsDefault());
            std::map<std::string, std::string> fields = config.ToFields();
            CHECK(fields == (std::map<std::string, std::string>({{"runtimeMicSource", micText}, {"gbaSlotConfig.type", slotText}, {"mods.wideOff", "true"}})));
            CHECK(RomConfig::FromFields(fields) == config);
        }
    }
}

TEST(RomConfig, everyStoredRowIsOneAStoreReplaces)
{
    RomConfig config;
    config.ConsoleType = RomConfig::Console::Dsi;
    config.DoubleArm9Clock = true;
    config.Mic = RomConfig::MicSource::Device;
    config.CustomName = config.GbaRomPath = config.LayoutId = config.ControllerProfileId = config.LuaScriptFolder = "x";
    config.Gba = RomConfig::GbaSlot::MotionPakRetail;
    config.WideViewWidth = config.WideCameraMaxWidth = 342;
    config.WideOff = config.WideCamera = config.GbaExpand = true;
    config.WideCameraReturnToCenter = config.WideCameraZoomOnText = false;
    config.WideCameraZoom = 1.5f;
    config.LuaScripts = {{"a.lua", true, {}}};
    std::map<std::string, std::string> fields = config.ToFields();
    CHECK(RomConfig::Keys().size() == fields.size());
    for (const std::string& key : RomConfig::Keys())
        CHECK(fields.count(key) == 1);
    CHECK(RomConfig::FromFields(fields) == config);
}

TEST(RomConfig, unknownMicAndWideOffTextsCountAsTheDefault)
{
    CHECK(RomConfig::FromFields({{"runtimeMicSource", "DEFAULT"}}).IsDefault());
    CHECK(RomConfig::FromFields({{"runtimeMicSource", "blow"}, {"gbaSlotConfig.type", "MotionPak"}, {"mods.wideOff", "false"}}).IsDefault());
}

// --rom-config wideViewWidth: off holds against the widescreen default, default follows it
TEST(RomConfig, theCommandLineSwitchesWidescreenOffOrToTheDefault)
{
    RomConfig config;
    std::string error;
    CHECK(config.Apply("wideViewWidth", "426", error) && config.WideViewWidth == 426 && !config.WideOff);
    CHECK(config.Apply("wideViewWidth", "off", error) && !config.WideViewWidth && config.WideOff);
    CHECK(config.Apply("wideViewWidth", "342", error) && config.WideViewWidth == 342 && !config.WideOff);
    CHECK(config.Apply("wideViewWidth", "default", error) && config.IsDefault());
    CHECK(!config.Apply("wideViewWidth", "wide", error) && config.IsDefault());
    CHECK(config.Apply("wideCameraMaxWidth", "512", error) && config.Apply("wideCameraMaxWidth", "default", error) && config.IsDefault());
    CHECK(!config.Apply("wideCameraMaxWidth", "off", error));
}

TEST(RomConfig, expandIsOffUntilItIsTurnedOn)
{
    RomConfig config;
    std::string error;
    CHECK(!config.GbaExpand);
    CHECK(config.Apply("gbaExpand", "on", error) && config.GbaExpand && !config.IsDefault());
    CHECK(config.ToFields() == (std::map<std::string, std::string>({{"mods.gbaExpand", "true"}})));
    CHECK(RomConfig::FromFields(config.ToFields()) == config);
    CHECK(config.Apply("gbaExpand", "off", error) && config.IsDefault());
    CHECK(!config.Apply("gbaExpand", "maybe", error) && config.IsDefault());
}

TEST(RomConfig, theDoubleArm9ClockIsOffUntilItIsTurnedOn)
{
    RomConfig config;
    CHECK(!config.DoubleArm9Clock);
    config.DoubleArm9Clock = true;
    CHECK(!config.IsDefault());
    CHECK(config.ToFields() == (std::map<std::string, std::string>({{"doubleArm9Clock", "true"}})));
    CHECK(RomConfig::FromFields(config.ToFields()) == config);
    CHECK(RomConfig::FromFields({{"doubleArm9Clock", "false"}}).IsDefault());
}

TEST(RomConfig, theKeyMappingIsDefaultUntilAProfileIsPicked)
{
    RomConfig config;
    std::string error;
    CHECK(config.Apply("key-mapping", "an-id", error) && config.ControllerProfileId == "an-id" && !config.IsDefault());
    CHECK(config.ToFields() == (std::map<std::string, std::string>({{"controllerProfileId", "an-id"}})));
    CHECK(RomConfig::FromFields(config.ToFields()) == config);
    CHECK_SAME(std::string("key mapping an-id"), config.Describe());
    CHECK(config.Apply("key-mapping", "default", error) && config.IsDefault());
}

TEST(RomConfig, noScriptsStoresNoRows)
{
    CHECK(RomConfig().ToFields().empty());
    CHECK(RomConfig().IsDefault());
}

}
