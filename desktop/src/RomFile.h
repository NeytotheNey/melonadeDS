// Reads header, banner, icon and RA hash from a ROM, plain or in a zip or 7z; any thread except the hash.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Frontend
{

// Largest ROM an archive entry may claim (512 MB); larger is not decompressed.
constexpr uint64_t kMaxRomSize = 1ull << 30;

// a ROM's bytes, read at any offset
class RomData
{
public:
    virtual ~RomData() = default;
    // up to [size] bytes at [offset]; fewer at the end
    virtual size_t Read(uint64_t offset, void* out, size_t size) = 0;
    virtual uint64_t Size() const = 0;
    // a read failed (a damaged archive, out of memory, cancelled), as opposed to a file that just isn't a ROM; worth trying again later
    virtual bool Failed() const { return false; }
};

// a plain ROM file (UTF-8 path); null when it can't be opened
std::unique_ptr<RomData> OpenRomFile(const std::filesystem::path& path);

enum class RomSystem { Ds, Gba };

struct RomInfo
{
    std::string GameCode;     // the header's four letters ("IRDO")
    std::string HeaderTitle;  // the header's 12-character title ("POKEMON W2")
    std::string Title;        // the banner's title in the language asked for, or English, or empty (no banner, or a blank one)
    std::string Developer;    // the banner title's last line, when it has more than one
    int TitleLanguage = -1;   // which banner language Title is in (0 Japanese, 1 English, ... 7 Korean), -1 with no title
    bool DsiWare = false;
    std::string RaHash;       // 32 lowercase hex digits; empty when rc_hash refused the ROM, or for a GBA ROM above 32 MiB
    std::vector<uint8_t> Icon; // 32 x 32 RGBA, empty when the banner has none (or one of a single color, as the app treats it)
};

// Reads header, banner (a GBA ROM has none) and RA hash; false if not a ROM of [system] or unreadable (RomData::Failed says which); any thread, several at once.
bool ReadRomInfo(RomData& data, RomSystem system, int language, RomInfo& out);

// Banner language from the Windows display language (0-7, English default); env var overrides for tests.
int BannerLanguage();

// the region a game code's last letter stands for ("USA", "Europe", "Japan", ...), or "Region X" for one it doesn't know
std::string RegionName(const std::string& gameCode);

// the system of the ROM file or archive entry [name] (UTF-8) by its ending, none for anything else
std::optional<RomSystem> SystemOfRomName(const std::string& name);
// .nds, .dsi and .gba files, and the archives the app reads them from
bool IsRomFileName(const std::filesystem::path& path);
bool IsArchiveName(const std::filesystem::path& path);

// The ROM in a .zip or .7z: the first file in archive order with extension .nds, .dsi or .ids, or without one the first .gba
struct ArchiveEntry
{
    std::string Name;    // its path inside the archive, UTF-8 (a zip's name without the UTF-8 flag is read as code page 437, as zip says)
    uint64_t Size = 0;   // uncompressed
    uint32_t Index = 0;  // the archive's own index for it
};
// ReadFailed: its list of files couldn't be read, worth trying again. Damaged: read, but it's no archive we can take or lies about its ROM.
enum class ArchiveProblem { None, ReadFailed, Damaged, NoRom };
// false when the archive has no ROM the app takes ([error] says why)
bool FindRomInArchive(const std::filesystem::path& archive, ArchiveEntry& entry, std::string& error, ArchiveProblem* problem = nullptr);
// Reads the entry on demand; [cancel] stops a decompression partway.
std::unique_ptr<RomData> OpenArchiveRom(const std::filesystem::path& archive, const ArchiveEntry& entry,
    const std::atomic<bool>* cancel = nullptr);
// The ROM at [path], plain or in an archive; null when it can't be read ([error] says why, if anything does)
std::unique_ptr<RomData> OpenRomOrArchive(const std::filesystem::path& path, std::string& error, const std::atomic<bool>* cancel = nullptr);
// The whole ROM's CRC32, which names a GBA game for cheats and EXPAND; none when it can't be read or [cancel] is set. Any thread
std::optional<uint32_t> ReadRomCrc32(const std::filesystem::path& path, const std::atomic<bool>& cancel);
// the entry unpacked into [dest] (through a temporary file next to it, so a failed unpack leaves nothing)
bool ExtractArchiveRom(const std::filesystem::path& archive, const ArchiveEntry& entry, const std::filesystem::path& dest, std::string& error,
    const std::atomic<bool>* cancel = nullptr);

}
