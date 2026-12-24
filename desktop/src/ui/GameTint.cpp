#include "GameTint.h"

#include <algorithm>
#include <cmath>

#include "CrestPattern.h"
#include "Library.h"
#include "lua/LuaText.h"

namespace Ui
{

namespace
{

constexpr int HUE_BINS = 24;
// a pixel below this chroma is near grey, near black or near white
constexpr int MIN_CHROMA = 40;
constexpr float MIN_SATURATION = 0.2f;
constexpr int MIN_VALUE = 48;
constexpr int MIN_ALPHA = 128;
// an icon needs a color on at least one pixel in this many, so that a stray pixel doesn't decide
constexpr size_t PIXELS_PER_COLORED_PIXEL = 64;

constexpr double MIN_CONTRAST = 7.0;
// the relative luminance of #0a0a0a, the ink on a tinted ground
constexpr double INK_LUMINANCE = 0.00304;
constexpr float LIGHTNESS_STEP = 0.01f;

// the weight and the weighted color of the pixels in a hue range
struct HueBin
{
    int64_t Weight = 0, Red = 0, Green = 0, Blue = 0;
};

uint32_t Pack(int red, int green, int blue)
{
    return 0xFF000000u | (uint32_t)blue << 16 | (uint32_t)green << 8 | (uint32_t)red;
}

std::array<int, 3> Channels(uint32_t color)
{
    return {(int)(color & 0xFF), (int)(color >> 8 & 0xFF), (int)(color >> 16 & 0xFF)};
}

// from 0 up to 6, with red at 0, green at 2 and blue at 4
float Hue(int red, int green, int blue, int value, int chroma)
{
    float hue = 0;
    if (value == red)
        hue = (float)(green - blue) / chroma;
    else if (value == green)
        hue = (float)(blue - red) / chroma + 2;
    else
        hue = (float)(red - green) / chroma + 4;
    return hue < 0 ? hue + 6 : hue;
}

// a bin counts with its two neighbors, so a color on the border of two bins isn't split
HueBin Around(const std::array<HueBin, HUE_BINS>& bins, int bin)
{
    HueBin sum;
    for (int i = bin + HUE_BINS - 1; i <= bin + HUE_BINS + 1; i++)
    {
        const HueBin& part = bins[i % HUE_BINS];
        sum.Weight += part.Weight;
        sum.Red += part.Red;
        sum.Green += part.Green;
        sum.Blue += part.Blue;
    }
    return sum;
}

// the ink is lighter than black, so a tint that passes with it also passes on black
bool IsReadable(uint32_t color)
{
    return (Luminance(color) + 0.05) / (INK_LUMINANCE + 0.05) >= MIN_CONTRAST;
}

// the color of [channels] at another HSL lightness, with its hue and saturation kept
uint32_t WithLightness(const std::array<int, 3>& channels, float from, float to)
{
    auto chromaRange = [](float lightness) { return 1 - std::abs(2 * lightness - 1); };
    float scale = chromaRange(from) > 0 ? chromaRange(to) / chromaRange(from) : 0.f;
    std::array<int, 3> out {};
    for (size_t i = 0; i < out.size(); i++)
        out[i] = std::clamp((int)std::lround((to + (channels[i] / 255.f - from) * scale) * 255), 0, 255);
    return Pack(out[0], out[1], out[2]);
}

}

uint32_t ComputeGameTint(const Frontend::LibraryEntry& entry)
{
    std::optional<uint32_t> tint;
    if (entry.Icon)
    {
        // the app widens the banner's 5 bits a channel by repeating the top ones, up to 1 more than RomIconBuilder's
        std::vector<uint8_t> icon = *entry.Icon;
        for (size_t i = 0; i < icon.size(); i++)
        {
            if (i % 4 != 3)
                icon[i] = (uint8_t)((icon[i] & 0xF8) | icon[i] >> 5);
        }
        tint = IconTint(icon);
    }
    return ChooseTint(tint, CrestSeed(entry));
}

uint32_t ChooseTint(std::optional<uint32_t> iconTint, std::string_view seed)
{
    if (iconTint)
        return *iconTint;
    // Java's String.hashCode, then Kotlin's mod, which is never negative
    uint32_t hash = 0;
    for (char16_t unit : Frontend::LuaText::ToUtf16(seed))
        hash = hash * 31 + unit;
    int64_t count = (int64_t)FALLBACK_TINTS.size();
    return FALLBACK_TINTS[(size_t)(((int32_t)hash % count + count) % count)];
}

std::optional<uint32_t> IconTint(const std::vector<uint8_t>& rgba)
{
    std::optional<uint32_t> color = StrongestColor(rgba);
    return color ? std::optional(ReadableTint(*color)) : std::nullopt;
}

std::optional<uint32_t> StrongestColor(const std::vector<uint8_t>& rgba)
{
    std::array<HueBin, HUE_BINS> bins {};
    size_t pixels = rgba.size() / 4, coloredPixels = 0;
    for (size_t i = 0; i < pixels; i++)
    {
        const uint8_t* pixel = &rgba[i * 4];
        if (pixel[3] < MIN_ALPHA)
            continue;
        int red = pixel[0], green = pixel[1], blue = pixel[2];
        int value = std::max({red, green, blue});
        int chroma = value - std::min({red, green, blue});
        if (value < MIN_VALUE || chroma < MIN_CHROMA || chroma < value * MIN_SATURATION)
            continue;

        HueBin& bin = bins[std::min((int)(Hue(red, green, blue, value, chroma) * HUE_BINS / 6), HUE_BINS - 1)];
        bin.Weight += chroma;
        bin.Red += (int64_t)red * chroma;
        bin.Green += (int64_t)green * chroma;
        bin.Blue += (int64_t)blue * chroma;
        coloredPixels++;
    }
    if (coloredPixels == 0 || coloredPixels < pixels / PIXELS_PER_COLORED_PIXEL)
        return std::nullopt;

    HueBin best;
    for (int bin = 0; bin < HUE_BINS; bin++)
    {
        HueBin around = Around(bins, bin);
        if (around.Weight > best.Weight)
            best = around;
    }
    return Pack((int)(best.Red / best.Weight), (int)(best.Green / best.Weight), (int)(best.Blue / best.Weight));
}

uint32_t ReadableTint(uint32_t color)
{
    std::array<int, 3> channels = Channels(color);
    auto [least, most] = std::minmax_element(channels.begin(), channels.end());
    float ownLightness = (*most + *least) / 510.f;
    float lightness = ownLightness;
    uint32_t tint = color;
    while (!IsReadable(tint) && lightness < 1)
    {
        lightness = std::min(lightness + LIGHTNESS_STEP, 1.f);
        tint = WithLightness(channels, ownLightness, lightness);
    }
    return tint;
}

double Luminance(uint32_t color)
{
    auto linear = [](int channel)
    {
        double value = channel / 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    std::array<int, 3> channels = Channels(color);
    return 0.2126 * linear(channels[0]) + 0.7152 * linear(channels[1]) + 0.0722 * linear(channels[2]);
}

}
