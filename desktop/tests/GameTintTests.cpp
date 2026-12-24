// A game's tint (ui/GameTint) against the app's GameTintTest
#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Library.h"
#include "Test.h"
#include "ui/GameTint.h"

namespace Tests
{

using namespace Ui;

namespace
{

// an icon of 1024 pixels with each color on the given number of them, and the rest transparent
std::vector<uint8_t> IconOf(const std::vector<std::pair<uint32_t, int>>& colors)
{
    std::vector<uint8_t> rgba;
    for (const auto& [color, count] : colors)
    {
        for (int i = 0; i < count; i++)
            rgba.insert(rgba.end(), {(uint8_t)color, (uint8_t)(color >> 8), (uint8_t)(color >> 16), (uint8_t)(color >> 24)});
    }
    rgba.resize(1024 * 4);
    return rgba;
}

double Contrast(uint32_t first, uint32_t second)
{
    auto [dark, light] = std::minmax({Luminance(first), Luminance(second)});
    return (light + 0.05) / (dark + 0.05);
}

bool Readable(uint32_t tint)
{
    return Contrast(tint, TintOf(0x000000)) >= 7 && Contrast(tint, TintOf(0x0A0A0A)) >= 7;
}

}

TEST(GameTint, theStrongestColorWinsOverGreyBlackWhiteAndTransparentPixels)
{
    std::vector<uint8_t> icon = IconOf({{TintOf(0xFFFFFF), 300}, {TintOf(0x101010), 300}, {TintOf(0x808080), 200}, {0x000000FF, 100},
        {TintOf(0x40C0FF), 60}});
    CHECK(StrongestColor(icon) == TintOf(0x40C0FF));
}

TEST(GameTint, saturationAndCountBothWeigh)
{
    // few vivid pixels beat more dull ones, and many dull ones beat few vivid ones
    CHECK(StrongestColor(IconOf({{TintOf(0x7080A0), 200}, {TintOf(0xFF8000), 60}})) == TintOf(0xFF8000));
    CHECK(StrongestColor(IconOf({{TintOf(0x7080A0), 900}, {TintOf(0xFF8000), 60}})) == TintOf(0x7080A0));
}

TEST(GameTint, redsOnBothSidesOfHueZeroCountTogether)
{
    CHECK(StrongestColor(IconOf({{TintOf(0xFF0010), 100}, {TintOf(0xFF1000), 100}, {TintOf(0x00FF00), 150}})) == TintOf(0xFF0808));
}

TEST(GameTint, anIconWithNoColorHasNoTint)
{
    CHECK_NONE(IconTint({}));
    CHECK_NONE(IconTint(IconOf({{TintOf(0xFFFFFF), 500}, {TintOf(0x000000), 500}})));
    // stray pixels don't make a tint
    CHECK_NONE(IconTint(IconOf({{TintOf(0xFFFFFF), 1000}, {TintOf(0xFF0000), 5}})));
}

TEST(GameTint, everyTintIsReadable)
{
    for (uint32_t red = 0; red <= 0xFF; red += 0x33)
    {
        for (uint32_t green = 0; green <= 0xFF; green += 0x33)
        {
            for (uint32_t blue = 0; blue <= 0xFF; blue += 0x33)
                CHECK(Readable(ReadableTint(TintOf(red << 16 | green << 8 | blue))));
        }
    }
    for (uint32_t tint : FALLBACK_TINTS)
        CHECK(Readable(tint));
}

// Exact values worked out from the Kotlin code, since everyTintIsReadable measures with the tested Luminance itself
TEST(GameTint, aDarkColorGetsTheAppsLighterOne)
{
    CHECK(ReadableTint(TintOf(0xCC0000)) == TintOf(0xFF6B6B));
    CHECK(ReadableTint(TintOf(0x0000FF)) == TintOf(0x8F8FFF));
    CHECK(ReadableTint(TintOf(0x333399)) == TintOf(0x9494DB));
}

TEST(GameTint, aReadableColorStaysAsItIs)
{
    CHECK(ReadableTint(TintOf(0xFFD23D)) == TintOf(0xFFD23D));
}

TEST(GameTint, theSeedPicksTheTintOnlyWithoutAnIconColor)
{
    CHECK(ChooseTint(TintOf(0x123456), "seed") == TintOf(0x123456));
    std::set<uint32_t> found;
    for (int i = 0; i < 500; i++)
        found.insert(ChooseTint(std::nullopt, "game " + std::to_string(i)));
    CHECK(found == std::set<uint32_t>(FALLBACK_TINTS.begin(), FALLBACK_TINTS.end()));
}

// Java's hashCode of these is 3526257, 2136331779 (an accent and an emoji, which is two units) and -1783317168
TEST(GameTint, theFallbackGoesByJavasStringHash)
{
    CHECK(ChooseTint(std::nullopt, "seed") == FALLBACK_TINTS[9]);
    CHECK(ChooseTint(std::nullopt, "Pok\xC3\xA9mon \xF0\x9F\x98\x80.nds") == FALLBACK_TINTS[3]);
    CHECK(ChooseTint(std::nullopt, "0123456789abcdef0123456789abcdef") == FALLBACK_TINTS[0]);
}

// The banner color (31, 20, 4) is #FFA420 in the desktop's icon and #FFA521 in the app's
TEST(GameTint, aGamesTintIsMadeFromTheAppsIconColors)
{
    Frontend::LibraryEntry entry;
    entry.FileName = "seed";
    CHECK(ComputeGameTint(entry) == FALLBACK_TINTS[9]);
    entry.Icon = std::make_shared<std::vector<uint8_t>>(IconOf({{TintOf(0xFFA420), 200}}));
    CHECK(ComputeGameTint(entry) == TintOf(0xFFA521));
}

}
