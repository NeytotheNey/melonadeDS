#include "FirmwareProfile.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <random>
#include <string_view>

#include "SPI_Firmware.h"

#include "Settings.h"

namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr int LANGUAGES = 6;
constexpr const char* MAC_KEY = "internal_mac_address";

// UTF-8 as UTF-16; what isn't valid UTF-8 is left out
std::u16string ToUtf16(const std::string& text)
{
    std::u16string out;
    for (size_t i = 0; i < text.size();)
    {
        unsigned char first = (unsigned char)text[i];
        int extra = first < 0x80 ? 0 : (first >> 5) == 6 ? 1 : (first >> 4) == 14 ? 2 : (first >> 3) == 30 ? 3 : -1;
        char32_t code = extra <= 0 ? first : first & (0x3F >> extra);
        bool isValid = extra >= 0 && i + extra < text.size();
        for (int k = 1; isValid && k <= extra; k++)
        {
            unsigned char next = (unsigned char)text[i + k];
            isValid = (next & 0xC0) == 0x80;
            code = (code << 6) | (next & 0x3F);
        }
        i += isValid ? extra + 1 : 1;
        if (!isValid || code > 0x10FFFF)
            continue;
        if (code < 0x10000)
            out += (char16_t)code;
        else
        {
            out += (char16_t)(0xD800 + ((code - 0x10000) >> 10));
            out += (char16_t)(0xDC00 + ((code - 0x10000) & 0x3FF));
        }
    }
    return out;
}

// valid UTF-16 as UTF-8
std::string ToUtf8(const std::u16string& text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); i++)
    {
        char32_t code = text[i];
        if (code >= 0xD800 && code < 0xDC00 && i + 1 < text.size())
            code = 0x10000 + ((code - 0xD800) << 10) + (text[++i] - 0xDC00);
        if (code < 0x80)
            out += (char)code;
        else if (code < 0x800)
            out += {(char)(0xC0 | (code >> 6)), (char)(0x80 | (code & 0x3F))};
        else if (code < 0x10000)
            out += {(char)(0xE0 | (code >> 12)), (char)(0x80 | ((code >> 6) & 0x3F)), (char)(0x80 | (code & 0x3F))};
        else
            out += {(char)(0xF0 | (code >> 18)), (char)(0x80 | ((code >> 12) & 0x3F)), (char)(0x80 | ((code >> 6) & 0x3F)), (char)(0x80 | (code & 0x3F))};
    }
    return out;
}

std::u16string FirmwareText(const std::string& text, size_t maxUnits)
{
    std::u16string units = ToUtf16(text);
    units.resize(MelonDSAndroid::cleanFirmwareText(units.data(), units.size(), maxUnits));
    return units;
}

}

std::string CutFirmwareText(const std::string& text, size_t maxUnits)
{
    return ToUtf8(FirmwareText(text, maxUnits));
}

int DaysInMonth(int month)
{
    return month == 2 ? 29 : month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

std::string BirthdayText(int day, int month)
{
    char text[32];
    snprintf(text, sizeof(text), "%02d/%02d", day, month);
    return text;
}

FirmwareProfile ReadFirmwareProfile(const Settings& settings)
{
    FirmwareProfile profile;
    std::string nickname = CutFirmwareText(settings.GetString("firmware_settings_nickname", ""), MelonDSAndroid::FIRMWARE_NICKNAME_LENGTH);
    if (!nickname.empty())
        profile.Nickname = nickname;
    profile.Message = CutFirmwareText(settings.GetString("firmware_settings_message", ""), MelonDSAndroid::FIRMWARE_MESSAGE_LENGTH);
    int language = settings.GetInt("firmware_settings_language", profile.Language);
    if (language >= 0 && language < LANGUAGES)
        profile.Language = language;
    int color = settings.GetInt("firmware_settings_colour", profile.Color);
    if (color >= 0 && color < FIRMWARE_COLORS)
        profile.Color = color;
    int day = 0, month = 0;
    if (sscanf(settings.GetString("firmware_settings_birthday", "").c_str(), "%2d/%2d", &day, &month) == 2 && month >= 1 && month <= 12 && day >= 1)
    {
        profile.BirthdayMonth = month;
        profile.BirthdayDay = std::min(day, DaysInMonth(month));
    }
    std::string mac = settings.GetString(MAC_KEY, "");
    if (IsMacAddress(mac))
        profile.MacAddress = mac;
    profile.RandomizesMac = settings.GetBool("internal_randomize_mac_address", false);
    profile.RandomizesDumpMac = settings.GetBool("custom_randomize_mac_address", false);
    return profile;
}

MelonDSAndroid::FirmwareConfiguration MakeFirmwareConfiguration(const FirmwareProfile& profile)
{
    using namespace MelonDSAndroid;
    FirmwareConfiguration config {};
    std::u16string nickname = FirmwareText(profile.Nickname, FIRMWARE_NICKNAME_LENGTH), message = FirmwareText(profile.Message, FIRMWARE_MESSAGE_LENGTH);
    std::copy(nickname.begin(), nickname.end(), config.username);
    config.usernameLength = nickname.size();
    std::copy(message.begin(), message.end(), config.message);
    config.messageLength = message.size();
    config.language = profile.Language;
    config.favouriteColour = profile.Color;
    config.birthdayDay = profile.BirthdayDay;
    config.birthdayMonth = profile.BirthdayMonth;
    // made here, as the shared code's rand() gives the same ones in each run
    std::string mac = profile.RandomizesMac ? RandomMacAddress() : profile.MacAddress;
    snprintf(config.macAddress, sizeof(config.macAddress), "%s", mac.c_str());
    return config;
}

std::string RandomMacAddress()
{
    std::random_device random;
    std::uniform_int_distribution<int> byte(0, 255);
    char text[18];
    snprintf(text, sizeof(text), "00:09:BF:%02X:%02X:%02X", (unsigned)byte(random) & 0xFF, (unsigned)byte(random) & 0xFF, (unsigned)byte(random) & 0xFF);
    return text;
}

void RandomizeMac(melonDS::Firmware& firmware)
{
    std::random_device random;
    std::uniform_int_distribution<int> byte(0, 255);
    melonDS::MacAddress& mac = firmware.GetHeader().MacAddr;
    for (int i = 3; i < 6; i++)
        mac[i] = (melonDS::u8)byte(random);
    // never a broadcast address
    mac[0] &= 0xFC;
    firmware.GetHeader().UpdateChecksum();
}

bool IsMacAddress(const std::string& text)
{
    if (text.size() != 17)
        return false;
    for (size_t i = 0; i < text.size(); i++)
    {
        if (i % 3 == 2 ? text[i] != ':' : !isxdigit((unsigned char)text[i]))
            return false;
    }
    return true;
}

void GiveNewProfileMacAddress(Settings& settings, bool isNew)
{
    if (!isNew)
        return;
    settings.SetStored(MAC_KEY, picojson::value(RandomMacAddress()));
    if (settings.Save())
        return;
    // it would be another one at the next start
    settings.SetStored(MAC_KEY, picojson::value(std::string()));
    fprintf(stderr, "firmware: the new profile's MAC address can't be stored, so it has the usual one\n");
}

bool IsNewProfile(const fs::path& profileDir)
{
    for (const char* name : {"settings.json", "library.db"})
    {
        std::error_code ec;
        // a file that can't be looked at counts as there
        if (fs::exists(profileDir / name, ec) || ec)
            return false;
    }
    return true;
}

}
