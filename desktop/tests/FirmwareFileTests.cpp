// Which firmware.bin a start takes, for a DS (LoadFirmwareFile) and a DSi (IsFirmwareFileUsable)
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "RunOptions.h"
#include "Test.h"

using namespace Frontend;
using namespace melonDS;
namespace fs = std::filesystem;

namespace
{

struct FirmwareFile
{
    fs::path Path = fs::temp_directory_path() / ("melonade-firmware-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~FirmwareFile()
    {
        std::error_code error;
        fs::remove(Path, error);
    }
    // a right header, with the user data where a 256 KB firmware has it
    void Write(size_t length) const
    {
        std::vector<u8> bytes(length, 0);
        Firmware::FirmwareHeader header(0);
        header.UserSettingsOffset = 0x3FE00 >> 3;
        memcpy(bytes.data(), &header, std::min(length, sizeof(header)));
        std::ofstream(Path, std::ios::binary).write((const char*)bytes.data(), (std::streamsize)bytes.size());
    }
};

}

TEST(FirmwareFile, aDsAndADsiTakeOneUpTo512Kb)
{
    FirmwareFile file;
    for (size_t length : {0x40000, 0x80000})
    {
        file.Write(length);
        Firmware firmware(0);
        CHECK(LoadFirmwareFile(file.Path.string(), firmware));
        CHECK(firmware.Length() == length);
        CHECK(IsFirmwareFileUsable(file.Path.string()));
    }
}

TEST(FirmwareFile, aLargerMissingOrEmptyOneIsRefused)
{
    FirmwareFile file;
    Firmware firmware(0);
    u32 generated = firmware.Length();
    CHECK(!LoadFirmwareFile(file.Path.string(), firmware));
    CHECK(!IsFirmwareFileUsable(file.Path.string()));
    for (size_t length : {0x80001, 0x100000, 0})
    {
        file.Write(length);
        CHECK(!LoadFirmwareFile(file.Path.string(), firmware));
        CHECK(firmware.Buffer() && firmware.Length() == generated);
        CHECK(!IsFirmwareFileUsable(file.Path.string()));
    }
}
