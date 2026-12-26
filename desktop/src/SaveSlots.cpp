#include "SaveSlots.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include "Portal.h"
#endif

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <ctime>

#include "PosixCompat.h"

#include "FileUtil.h"
#include "ImageFile.h"
#include "Settings.h"

using namespace melonDS;
namespace fs = std::filesystem;

namespace Frontend
{

namespace
{

constexpr int kShotW = 256, kShotH = 384;

// Java's String.hashCode over the path's UTF-16, the same kind of number the app names its screenshot folders with (the ROM URI's hash)
#ifdef _WIN32
std::string FolderName(const fs::path& path)
{
    std::wstring text = path.wstring();
    int32_t hash = 0;
    for (wchar_t c : text)
        hash = (int32_t)(31u * (uint32_t)hash + (uint16_t)c);
    return std::to_string(hash);
}
#else
// Linux paths are bytes and wstring() throws, so UTF-16 is built from UTF-8 to hash as on Windows.
std::string FolderName(const std::string& utf8)
{
    int32_t hash = 0;
    auto add = [&](uint32_t unit) { hash = (int32_t)(31u * (uint32_t)hash + (uint16_t)unit); };
    size_t i = 0;
    while (i < utf8.size())
    {
        unsigned char lead = (unsigned char)utf8[i];
        int extra = lead >= 0xF0 && lead <= 0xF4 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC2 && lead < 0xE0 ? 1 : 0;
        uint32_t code = extra == 3 ? lead & 0x07u : extra == 2 ? lead & 0x0Fu : extra == 1 ? lead & 0x1Fu : lead;
        bool valid = lead < 0x80 || extra > 0;
        for (int k = 1; valid && k <= extra; k++)
        {
            unsigned char next = i + k < utf8.size() ? (unsigned char)utf8[i + k] : 0;
            valid = (next & 0xC0) == 0x80;
            code = (code << 6) | (next & 0x3Fu);
        }
        // overlong forms, surrogates and code points past U+10FFFF aren't UTF-8
        valid = valid && !(extra == 2 && (code < 0x800 || (code >= 0xD800 && code <= 0xDFFF)))
            && !(extra == 3 && (code < 0x10000 || code > 0x10FFFF));
        if (!valid)
        {
            add(lead);
            i++;
            continue;
        }
        if (code >= 0x10000)
        {
            add(0xD800 + ((code - 0x10000) >> 10));
            add(0xDC00 + ((code - 0x10000) & 0x3FF));
        }
        else
            add(code);
        i += (size_t)extra + 1;
    }
    return std::to_string(hash);
}
#endif

std::string FormatTime(time_t when)
{
    tm local {};
    if (localtime_s(&local, &when) != 0)
        return "";
    static const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int hour = local.tm_hour % 12;
    char text[64];
    snprintf(text, sizeof(text), "%s %d, %d, %d:%02d %s", kMonths[local.tm_mon], local.tm_mday, local.tm_year + 1900, hour ? hour : 12,
        local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
    return text;
}

}

std::string SlotName(int slot)
{
    return slot == 0 ? "Quick slot" : "Slot " + std::to_string(slot);
}

void SaveSlots::SetGame(const fs::path& rom, RomSystem system, const fs::path& stateDir, const fs::path& profileDir)
{
    Rom = rom;
    Dir = stateDir.empty() ? rom.parent_path() : stateDir;
    if (Dir.empty())
        Dir = ".";
    // a DS and a GBA game with one name share neither a slot nor a picture
    fs::path name = rom.stem();
    if (system == RomSystem::Gba)
        name += ".gba";
    Prefix = name;
    Prefix += ".ml";
    // Per-ROM folder keyed by the resolved lowercase path, as Windows compares paths.
    std::error_code ec;
    fs::path where = AbsolutePath(Dir / name, ec);
    fs::path resolved = IsNetworkPath(where) ? where : fs::weakly_canonical(where, ec);
#ifdef _WIN32
    std::wstring key = NormalPath(ec ? where : resolved).make_preferred().wstring();
    if (!key.empty())
        CharLowerBuffW(key.data(), (DWORD)key.size());
    ShotDir = profileDir / "ss_screenshots" / FolderName(fs::path(key));
#else
    // the bytes as they are, ASCII lowercased as Windows does; other letters keep their case (no locale-free way to lowercase them)
    std::string key = (ec ? where : resolved).lexically_normal().native();
    for (char& c : key)
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    ShotDir = profileDir / "ss_screenshots" / FolderName(key);
#endif
}

fs::path SaveSlots::StatePath(int slot) const
{
    fs::path name = Prefix;
    name += std::to_string(std::clamp(slot, 0, kCount - 1));
    return Dir / name;
}

fs::path SaveSlots::ScreenshotPath(int slot) const
{
    return ShotDir / (std::to_string(slot) + ".png");
}

std::string SaveSlots::FileNames() const
{
    return PathToUtf8(Prefix) + "0 \xe2\x80\x93 .ml8";
}

std::vector<SaveSlots::Slot> SaveSlots::List() const
{
    std::vector<Slot> slots;
    for (int i = 0; i < kCount; i++)
    {
        Slot slot;
        slot.Number = i;
        slot.File = StatePath(i);
#ifdef _WIN32
        struct _stat64 st {};
        if (!Rom.empty() && _wstat64(slot.File.c_str(), &st) == 0 && (st.st_mode & _S_IFREG))
#else
        struct stat st {};
        if (!Rom.empty() && stat(slot.File.c_str(), &st) == 0 && S_ISREG(st.st_mode))
#endif
        {
            slot.Exists = true;
            // the write time, so a slot saved again gets its new picture (on Windows not within the same second, as it's in whole ones)
            std::error_code timeError;
            slot.Stamp = (long long)fs::last_write_time(slot.File, timeError).time_since_epoch().count();
            slot.When = FormatTime(st.st_mtime);
            std::error_code ec;
            fs::path shot = ScreenshotPath(i);
            if (fs::is_regular_file(shot, ec))
                slot.Screenshot = shot;
        }
        slots.push_back(std::move(slot));
    }
    return slots;
}

bool SaveSlots::WriteScreenshot(int slot, const std::vector<u8>& frame, int width, int height, int topWidth, int topMargin, int nativeLeft,
    int nativeTop) const
{
    if (Rom.empty() || topWidth < 256 || width <= 0 || width % topWidth != 0)
        return false;
    if (nativeLeft < 0 || nativeLeft > topWidth - 256 || nativeTop < 0 || nativeTop > 2 * topMargin)
        return false;
    int scale = width / topWidth;
    int rows = (386 + 2 * topMargin) * scale;
    if (height < rows || frame.size() < (size_t)width * height * 4)
        return false;
    // where each screen's 256 x 192 starts in the frame, in its pixels
    int topX = nativeLeft * scale, topY = nativeTop * scale;
    int bottomX = nativeLeft * scale, bottomY = (194 + 2 * topMargin) * scale;
    std::vector<u8> shot((size_t)kShotW * kShotH * 4);
    for (int y = 0; y < kShotH; y++)
    {
        bool top = y < 192;
        int x0 = top ? topX : bottomX, y0 = (top ? topY : bottomY) + (y % 192) * scale;
        for (int x = 0; x < kShotW; x++)
        {
            // the average of the scale x scale block the DS pixel covers
            unsigned sum[4] = {};
            for (int dy = 0; dy < scale; dy++)
            {
                const u8* p = &frame[((size_t)(y0 + dy) * width + x0 + x * scale) * 4];
                for (int dx = 0; dx < scale; dx++, p += 4)
                {
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                }
            }
            u8* out = &shot[((size_t)y * kShotW + x) * 4];
            unsigned n = (unsigned)(scale * scale);
            out[0] = (u8)((sum[0] + n / 2) / n);
            out[1] = (u8)((sum[1] + n / 2) / n);
            out[2] = (u8)((sum[2] + n / 2) / n);
            out[3] = 255;
        }
    }
    return WritePicture(slot, shot, kShotW, kShotH);
}

bool SaveSlots::WriteOneScreenshot(int slot, const std::vector<u8>& frame, int width, int height) const
{
    if (Rom.empty() || width <= 0 || height <= 0 || frame.size() < (size_t)width * height * 4)
        return false;
    return WritePicture(slot, frame, width, height);
}

bool SaveSlots::WritePicture(int slot, const std::vector<u8>& rgba, int width, int height) const
{
    std::error_code ec;
    MakeFolders(ShotDir, ec);
    return WritePng(ScreenshotPath(slot), rgba, width, height);
}

void SaveSlots::DeleteScreenshot(int slot) const
{
    std::error_code ec;
    fs::remove(ScreenshotPath(slot), ec);
}

bool SaveSlots::Delete(int slot) const
{
    fs::path file = StatePath(slot);
    std::error_code ec;
    if (file.empty() || !fs::exists(file, ec))
        return false;
    // Recycle bin needs a full path and a double-zero list; FOF_WANTNUKEWARNING asks if there is no bin.
#ifndef _WIN32
    // Linux: the portal's trash, as Windows' recycle bin; without a portal, or when it fails, deleted for good
    if (Portal::TrashFile(PathToUtf8(file)) && !fs::exists(file, ec))
    {
        DeleteScreenshot(slot);
        printf("slot %d deleted: %s (in the trash)\n", slot, PathToUtf8(file).c_str());
        return true;
    }
    if (!fs::remove(file, ec) || ec)
    {
        fprintf(stderr, "slot %d: can't delete %s\n", slot, PathToUtf8(file).c_str());
        return false;
    }
    DeleteScreenshot(slot);
    printf("slot %d deleted: %s (for good, no trash)\n", slot, PathToUtf8(file).c_str());
    return true;
#else
    std::wstring from = NormalPath(AbsolutePath(file, ec)).wstring();
    if (ec || from.empty())
        return false;
    from.push_back(L'\0');
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op {};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_NOERRORUI | FOF_SILENT;
    if (SHFileOperationW(&op) != 0 || op.fAnyOperationsAborted || fs::exists(file, ec))
    {
        fprintf(stderr, "slot %d: can't delete %s\n", slot, PathToUtf8(file).c_str());
        return false;
    }
    DeleteScreenshot(slot);
    printf("slot %d deleted: %s (in the recycle bin)\n", slot, PathToUtf8(file).c_str());
    return true;
#endif
}

}
