// The generated firmware's settings (the app's firmware_settings_* and MAC address keys): the player's name, birthday and the like.
#pragma once

#include <filesystem>
#include <string>

#include "Configuration.h"

namespace melonDS { class Firmware; }

namespace Frontend
{

class Settings;

constexpr int FIRMWARE_COLORS = 16;

struct FirmwareProfile
{
    std::string Nickname = "melonDS"; // UTF-8, as the message
    std::string Message;
    int Language = 1;                 // the firmware's: 0 Japanese, 1 English, 2 French, 3 German, 4 Italian, 5 Spanish
    int Color = 0;                    // the firmware's color number, below FIRMWARE_COLORS
    int BirthdayDay = 1, BirthdayMonth = 1;
    std::string MacAddress;           // empty: the generated firmware's own
    bool RandomizesMac = false;       // a new one at each start, with the generated firmware
    bool RandomizesDumpMac = false;   // and with the user's own
};

// What's stored, with anything a DS couldn't have replaced by its default.
FirmwareProfile ReadFirmwareProfile(const Settings& settings);
// For the generated firmware: text cut to what fits, and a random MAC address already made.
MelonDSAndroid::FirmwareConfiguration MakeFirmwareConfiguration(const FirmwareProfile& profile);

// [text] as the firmware can hold it: at most [maxUnits] UTF-16 units, without halves of a pair
std::string CutFirmwareText(const std::string& text, size_t maxUnits);

int DaysInMonth(int month);
// firmware_settings_birthday's text, DD/MM
std::string BirthdayText(int day, int month);

// "00:09:BF:..." with three random bytes, as the app makes them
std::string RandomMacAddress();
bool IsMacAddress(const std::string& text);
// a dump's maker bytes stay, as in the app
void RandomizeMac(melonDS::Firmware& firmware);
// A profile made just now gets a MAC address of its own, once; one that has been used keeps the generated firmware's.
void GiveNewProfileMacAddress(Settings& settings, bool isNew);
// Before anything is written into [profileDir]: nothing of ours is in it yet
bool IsNewProfile(const std::filesystem::path& profileDir);

}
