// Shared by the desktop frontend and tools/jitverify: --press, --set, file reading, --bios.
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "Args.h"
#include "GPU.h"
#include "Platform.h"
#include "SPI_Firmware.h"
#include "types.h"

namespace Frontend
{

// --press FRAME[-LAST]:key[+key...]: keys held over frames FROM..TO
struct KeyPress { melonDS::u32 From, To, Mask; };

// --press keys held for FRAME..LAST, or 6 frames; frames count from 0 after reset or --state.
inline bool ParsePress(const std::string& spec, KeyPress& press)
{
    static const struct { const char* Name; melonDS::u32 Bit; } kKeys[] = {
        {"a", 0}, {"b", 1}, {"select", 2}, {"start", 3}, {"right", 4}, {"left", 5}, {"up", 6},
        {"down", 7}, {"r", 8}, {"l", 9}, {"x", 10}, {"y", 11},
    };
    size_t colon = spec.find(':');
    if (colon == std::string::npos) return false;
    std::string range = spec.substr(0, colon);
    size_t dash = range.find('-');
    press.From = strtoul(range.c_str(), nullptr, 10);
    press.To = dash == std::string::npos ? press.From + 5 : strtoul(range.c_str() + dash + 1, nullptr, 10);
    press.Mask = 0;
    std::string keys = spec.substr(colon + 1);
    size_t pos = 0;
    for (;;)
    {
        size_t plus = keys.find('+', pos);
        std::string key = keys.substr(pos, plus == std::string::npos ? std::string::npos : plus - pos);
        bool found = false;
        for (const auto& k : kKeys)
        {
            if (key == k.Name) { press.Mask |= 1u << k.Bit; found = true; }
        }
        if (!found) return false;
        if (plus == std::string::npos) break;
        pos = plus + 1;
    }
    return press.To >= press.From;
}

// the keys the presses hold on a frame
inline melonDS::u32 PressMask(const std::vector<KeyPress>& presses, melonDS::u32 frame)
{
    melonDS::u32 mask = 0;
    for (const KeyPress& press : presses)
    {
        if (frame >= press.From && frame <= press.To)
            mask |= press.Mask;
    }
    return mask;
}

// Core debug switches --set can change; applied before the first frame.
struct BoolSwitch { const char* Name; bool melonDS::GPU::* Field; };
struct IntSwitch { const char* Name; int melonDS::GPU::* Field; };

inline const BoolSwitch kBoolSwitches[] = {
    {"DeferCapture2D", &melonDS::GPU::DeferCapture2D},
    {"EngineBNoHold", &melonDS::GPU::EngineBNoHold},
    {"EarlyFlushCapture", &melonDS::GPU::EarlyFlushCapture},
    {"ShadowMaskLineClear", &melonDS::GPU::ShadowMaskLineClear},
    {"ShadowMaskDepthTest", &melonDS::GPU::ShadowMaskDepthTest},
    {"EqualDepthMargin", &melonDS::GPU::EqualDepthMargin},
    {"ComputeDirectDispatch", &melonDS::GPU::ComputeDirectDispatch},
    {"ComputeGrow", &melonDS::GPU::ComputeGrow},
    {"ComputeRooms", &melonDS::GPU::ComputeRooms},
    {"ComputeWarm", &melonDS::GPU::ComputeWarm},
    {"ShaderCache", &melonDS::GPU::ShaderCache},
    {"ComputeTimers", &melonDS::GPU::ComputeTimers},
    {"ComputePeaks", &melonDS::GPU::ComputePeaks},
    {"ComputeSync", &melonDS::GPU::ComputeSync},
    {"ComputePaceLog", &melonDS::GPU::ComputePaceLog},
    {"GLPaceLog", &melonDS::GPU::GLPaceLog},
    {"VKPriority", &melonDS::GPU::VKPriority},
    {"ComputeWhy", &melonDS::GPU::ComputeWhy},
    {"BlitFlushCapture", &melonDS::GPU::BlitFlushCapture},
    {"LateBlit", &melonDS::GPU::LateBlit},
    {"BlitAfterReadback", &melonDS::GPU::BlitAfterReadback},
    {"Filter2DLogging", &melonDS::GPU::Filter2DLogging},
    {"Hash2DLogging", &melonDS::GPU::Hash2DLogging},
    {"Hash3DLogging", &melonDS::GPU::Hash3DLogging},
    {"Hash3DFullLogging", &melonDS::GPU::Hash3DFullLogging},
    {"ComputeSSBO", &melonDS::GPU::ComputeSSBO},
    {"WidePolys", &melonDS::GPU::WidePolys},
    {"WideY", &melonDS::GPU::WideY},
    {"PreciseDepth", &melonDS::GPU::PreciseDepth},
    // the frontend's deband flag (GPU::OutputCap): the window doesn't deband, so this stands in for the app's
    {"OutputCapDeband", &melonDS::GPU::OutputCapDeband},
};

inline const IntSwitch kIntSwitches[] = {
    {"CaptureSpinUs", &melonDS::GPU::CaptureSpinUs},
    // 0 draws every render (2, the default, leaves renders out while the GPU is behind), for frame-by-frame compares
    {"ComputePace", &melonDS::GPU::ComputePace},
    {"GLPace", &melonDS::GPU::GLPace},
    // the 3D scene divisor (1 draws every scene), until the adaptive_3d setting sets its own
    {"Adaptive3D", &melonDS::GPU::Adaptive3D},
    {"HiresCaptureDebug", &melonDS::GPU::HiresCaptureDebug},
    {"GLTransSkip", &melonDS::GPU::GLTransSkip},
    {"GLEdgeSkip", &melonDS::GPU::GLEdgeSkip},
    {"GLEdgeMark", &melonDS::GPU::GLEdgeMark},
    {"GLEdgeFast", &melonDS::GPU::GLEdgeFast},
    {"GLClearFast", &melonDS::GPU::GLClearFast},
    {"GLNoDiscard", &melonDS::GPU::GLNoDiscard},
    {"GLBufOrphan", &melonDS::GPU::GLBufOrphan},
    {"GLSeams", &melonDS::GPU::GLSeams},
    {"GLTexProbe", &melonDS::GPU::GLTexProbe},
    {"GLTexCache", &melonDS::GPU::GLTexCache},
    {"CompClear", &melonDS::GPU::CompClear},
    {"Comp1x", &melonDS::GPU::Comp1x},
    {"CompSkipHidden", &melonDS::GPU::CompSkipHidden},
    {"CompShownHalves", &melonDS::GPU::CompShownHalves},
    {"SkipScreen", &melonDS::GPU::SkipScreen},
    {"WideField", &melonDS::GPU::WideField},
    {"WideWeather", &melonDS::GPU::WideWeather},
    {"Filter2DRows", &melonDS::GPU::Filter2DRows},
    {"OutputCap", &melonDS::GPU::OutputCap},
    {"OutputCapNeed", &melonDS::GPU::OutputCapNeed},
    {"OutputCap3D", &melonDS::GPU::OutputCap3D},
    {"GLTimers", &melonDS::GPU::GLTimers},
    {"SceneStats", &melonDS::GPU::SceneStats},
    {"ComputeCheck", &melonDS::GPU::ComputeCheck},
    {"ComputeBin", &melonDS::GPU::ComputeBin},
    {"ComputeCalc", &melonDS::GPU::ComputeCalc},
    {"ComputeFlat", &melonDS::GPU::ComputeFlat},
    // computefuse: -1 (default) by GPU, 0 off, 1 fused, 2 check, +4 a chunk every 128 polygons
    {"ComputeFuse", &melonDS::GPU::ComputeFuse},
    {"ComputeOpt", &melonDS::GPU::ComputeOpt},
    {"HeldTo2DThread", &melonDS::GPU::HeldTo2DThread},
    // Compute: 3D textures at 4 times their size, 0 off, 1 xBRZ, 2 xBRZ with the original cut-out edges
    {"TexUpscale", &melonDS::GPU::TexUpscale},
};

inline bool ApplySet(melonDS::GPU& gpu, const std::string& set)
{
    size_t eq = set.find('=');
    if (eq == std::string::npos)
        return false;
    std::string name = set.substr(0, eq);
    int value = (int)strtol(set.c_str() + eq + 1, nullptr, 0);
    for (const BoolSwitch& s : kBoolSwitches)
    {
        if (name == s.Name)
        {
            gpu.*s.Field = value != 0;
            return true;
        }
    }
    for (const IntSwitch& s : kIntSwitches)
    {
        if (name == s.Name)
        {
            gpu.*s.Field = value;
            return true;
        }
    }
    return false;
}

inline void ListSets()
{
    for (const BoolSwitch& s : kBoolSwitches) printf("%s (0/1)\n", s.Name);
    for (const IntSwitch& s : kIntSwitches) printf("%s (number)\n", s.Name);
}

inline bool ReadFile(const std::string& path, std::vector<melonDS::u8>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    fseeko64(f, 0, SEEK_END);
    melonDS::s64 len = ftello64(f);
    fseeko64(f, 0, SEEK_SET);
    out.resize((size_t)std::max<melonDS::s64>(len, 0));
    bool ok = len >= 0 && fread(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

// whether the header's place for the user data, which the core trusts, is in the file, with room for the Wi-Fi settings before it
inline bool IsFirmwareUsable(const melonDS::Firmware& firmware)
{
    if (!firmware.Buffer())
        return false;
    melonDS::u32 userData = firmware.GetUserDataOffset();
    return userData >= 0xA00 && userData + 0x200 <= firmware.Length();
}

// Without a buffer when there's no such file or it's over 512 KB, which the core's constructor would write past its buffer.
inline melonDS::Firmware ReadFirmwareFile(const std::string& path)
{
    constexpr melonDS::u64 MAX_LENGTH = 0x80000;
    melonDS::Platform::FileHandle* f = melonDS::Platform::OpenFile(path, melonDS::Platform::FileMode::Read);
    bool canRead = f && melonDS::Platform::FileLength(f) <= MAX_LENGTH;
    melonDS::Firmware firmware(canRead ? f : nullptr);
    if (f)
        melonDS::Platform::CloseFile(f);
    return firmware;
}

inline bool IsFirmwareFileUsable(const std::string& path)
{
    return IsFirmwareUsable(ReadFirmwareFile(path));
}

// A DS's firmware.bin into [firmware]; false, and [firmware] as it was, without one or with a damaged one, which is said.
inline bool LoadFirmwareFile(const std::string& path, melonDS::Firmware& firmware)
{
    if (!melonDS::Platform::FileExists(path))
        return false;
    melonDS::Firmware loaded = ReadFirmwareFile(path);
    if (!IsFirmwareUsable(loaded))
    {
        fprintf(stderr, "%s is damaged, so a generated firmware is used\n", path.c_str());
        return false;
    }
    firmware = std::move(loaded);
    firmware.UpdateChecksums();
    return true;
}

// --bios DIR loads bios9.bin, bios7.bin and firmware.bin if present; false if unreadable.
inline bool LoadBiosDir(const std::string& dir, melonDS::NDSArgs& args, bool& haveFirmware)
{
    haveFirmware = false;
    if (dir.empty())
        return true;
    std::vector<melonDS::u8> bios9, bios7;
    if (!ReadFile(dir + "/bios9.bin", bios9) || bios9.size() != melonDS::ARM9BIOSSize
        || !ReadFile(dir + "/bios7.bin", bios7) || bios7.size() != melonDS::ARM7BIOSSize)
    {
        fprintf(stderr, "can't read bios9.bin and bios7.bin in %s\n", dir.c_str());
        return false;
    }
    memcpy(args.ARM9BIOS->data(), bios9.data(), melonDS::ARM9BIOSSize);
    memcpy(args.ARM7BIOS->data(), bios7.data(), melonDS::ARM7BIOSSize);

    haveFirmware = LoadFirmwareFile(dir + "/firmware.bin", args.Firmware);
    return true;
}

}
