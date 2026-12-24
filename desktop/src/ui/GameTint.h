// A game's tint, the same as the app's (GameTint.kt): its icon's strongest color, else one that always goes with its crest.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace Frontend
{
struct LibraryEntry;
}

namespace Ui
{

// 0xRRGGBB as an opaque color with red in the low byte, as ImU32 and an icon's pixels have it
constexpr uint32_t TintOf(uint32_t rgb)
{
    return 0xFF000000u | (rgb & 0xFF) << 16 | (rgb & 0xFF00) | (rgb >> 16 & 0xFF);
}

// The tints of games whose icon has no color; each keeps the contrast ReadableTint gives.
constexpr std::array<uint32_t, 12> FALLBACK_TINTS = {
    TintOf(0xFF7468), TintOf(0xFF9D2E), TintOf(0xFFD23D), TintOf(0xF4F03A), TintOf(0x8FF06A), TintOf(0x3FE0C0),
    TintOf(0x5FD8FF), TintOf(0x7FB2FF), TintOf(0xA99BFF), TintOf(0xC98BFF), TintOf(0xFF8FC7), TintOf(0xE0A95C),
};

// Too slow for every frame: the library keeps it in LibraryEntry::GameTint, which is what the screens use.
uint32_t ComputeGameTint(const Frontend::LibraryEntry& entry);

// [iconTint], else the fallback that always goes with [seed] (UTF-8)
uint32_t ChooseTint(std::optional<uint32_t> iconTint, std::string_view seed);
// the strongest color in an icon's RGBA pixels, light enough to read; none when the icon has none
std::optional<uint32_t> IconTint(const std::vector<uint8_t>& rgba);
// the mean color of the hue range with the most chroma, over all pixels that have a color
std::optional<uint32_t> StrongestColor(const std::vector<uint8_t>& rgba);
// [color] made lighter until it has a contrast of 7:1 on black and under #0a0a0a letters
uint32_t ReadableTint(uint32_t color);
// WCAG relative luminance, from 0 for black to 1 for white
double Luminance(uint32_t color);

}
