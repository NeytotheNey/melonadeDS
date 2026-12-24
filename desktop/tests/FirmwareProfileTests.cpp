// The generated firmware's settings: the app's keys, and everything a DS couldn't have cut or replaced
#include <filesystem>
#include <fstream>
#include <string>

#include "SPI_Firmware.h"

#include "FirmwareProfile.h"
#include "Settings.h"
#include "Test.h"

using namespace Frontend;
namespace fs = std::filesystem;

namespace
{

FirmwareProfile WithValue(const char* key, const picojson::value& value)
{
    Settings settings;
    settings.Override(key, value);
    return ReadFirmwareProfile(settings);
}

FirmwareProfile With(const char* key, const std::string& text) { return WithValue(key, picojson::value(text)); }

}

TEST(FirmwareProfile, anEmptyProfileIsTheGeneratedFirmwareAsItIs)
{
    MelonDSAndroid::FirmwareConfiguration config = MakeFirmwareConfiguration(ReadFirmwareProfile(Settings()));
    melonDS::Firmware firmware(0);
    const auto& user = firmware.GetEffectiveUserData();
    CHECK(std::u16string(config.username, config.usernameLength) == std::u16string(user.Nickname, user.NameLength));
    CHECK_EQ((int)user.MessageLength, (int)config.messageLength);
    CHECK_EQ(user.Settings & 7, config.language);
    CHECK_EQ((int)user.FavoriteColor, config.favouriteColour);
    CHECK_EQ((int)user.BirthdayDay, config.birthdayDay);
    CHECK_EQ((int)user.BirthdayMonth, config.birthdayMonth);
    CHECK(!config.randomizeMacAddress && config.macAddress[0] == 0);
}

TEST(FirmwareProfile, storedValuesAreRead)
{
    CHECK(With("firmware_settings_nickname", "Ann").Nickname == "Ann");
    CHECK(With("firmware_settings_message", "Hi").Message == "Hi");
    CHECK_EQ(0, With("firmware_settings_language", "0").Language);
    CHECK_EQ(15, WithValue("firmware_settings_colour", picojson::value(15.0)).Color);
    FirmwareProfile birthday = With("firmware_settings_birthday", "24/12");
    CHECK(birthday.BirthdayDay == 24 && birthday.BirthdayMonth == 12);
    CHECK(BirthdayText(4, 7) == "04/07");
    MelonDSAndroid::FirmwareConfiguration config = MakeFirmwareConfiguration(With("internal_mac_address", "00:09:BF:0A:1B:2C"));
    CHECK(std::string(config.macAddress) == "00:09:BF:0A:1B:2C");
}

TEST(FirmwareProfile, whatADsCannotHoldIsCutOrReplaced)
{
    CHECK(With("firmware_settings_nickname", "").Nickname == "melonDS");
    CHECK(With("firmware_settings_nickname", "0123456789abc").Nickname == "0123456789");
    // an emoji is two units and never cut in half; what isn't UTF-8 goes
    CHECK(CutFirmwareText("12345678\xF0\x9F\x8D\x88x", 10) == "12345678\xF0\x9F\x8D\x88");
    CHECK(CutFirmwareText("123456789\xF0\x9F\x8D\x88", 10) == "123456789");
    CHECK(CutFirmwareText("a\xFF\xC3z\xE3\x81", 10) == "az");
    CHECK(CutFirmwareText("\xE3\x82\xAB\xC3\xA9", 10) == "\xE3\x82\xAB\xC3\xA9");
    CHECK_EQ(26, (int)MakeFirmwareConfiguration(With("firmware_settings_message", std::string(1000, 'm'))).messageLength);
    CHECK_EQ(1, With("firmware_settings_language", "7").Language);
    CHECK_EQ(0, WithValue("firmware_settings_colour", picojson::value(16.0)).Color);
    for (const char* text : {"", "x", "0/5", "5/13", "-3/2", "1"})
        CHECK(With("firmware_settings_birthday", text).BirthdayDay == 1 && With("firmware_settings_birthday", text).BirthdayMonth == 1);
    CHECK_EQ(29, With("firmware_settings_birthday", "31/02").BirthdayDay);
    CHECK(With("internal_mac_address", "00:09:BF:0A:1B").MacAddress.empty());
    CHECK(With("internal_mac_address", "00:09:BF:0A:1B:2G").MacAddress.empty());
}

TEST(FirmwareProfile, randomMacAddressesAreADsAndDiffer)
{
    std::string first = RandomMacAddress();
    CHECK(IsMacAddress(first) && first.starts_with("00:09:BF:"));
    bool differs = false;
    for (int i = 0; i < 5; i++)
        differs |= RandomMacAddress() != first;
    CHECK(differs);
    Settings settings;
    settings.Override("internal_mac_address", picojson::value(std::string("00:09:BF:00:00:00")));
    settings.Override("internal_randomize_mac_address", picojson::value(true));
    CHECK(IsMacAddress(MakeFirmwareConfiguration(ReadFirmwareProfile(settings)).macAddress));
}

TEST(FirmwareProfile, onlyANewProfileGetsAMacAddressAndKeepsIt)
{
    std::error_code ec;
    fs::path root = fs::temp_directory_path(ec) / "melonade-tests-firmware-mac";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);
    CHECK(IsNewProfile(root));
    std::string mac;
    {
        Settings settings;
        settings.Load(root);
        GiveNewProfileMacAddress(settings, IsNewProfile(root));
        mac = settings.GetString("internal_mac_address", "");
    }
    CHECK(IsMacAddress(mac));
    CHECK(!IsNewProfile(root));
    {
        Settings settings;
        settings.Load(root);
        GiveNewProfileMacAddress(settings, IsNewProfile(root));
        CHECK(settings.GetString("internal_mac_address", "") == mac);
    }
    // used without a changed setting: the library's there
    fs::remove(root / "settings.json", ec);
    std::ofstream(root / "library.db") << "x";
    {
        Settings settings;
        settings.Load(root);
        GiveNewProfileMacAddress(settings, IsNewProfile(root));
        CHECK(settings.GetString("internal_mac_address", "").empty());
    }
    // a profile that can't be written: no address that the next start wouldn't have
    Settings settings;
    settings.Load(root / "library.db");
    GiveNewProfileMacAddress(settings, true);
    CHECK(settings.GetString("internal_mac_address", "").empty());
    fs::remove_all(root, ec);
}
