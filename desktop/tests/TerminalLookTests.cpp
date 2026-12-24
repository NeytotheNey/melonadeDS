// The Terminal look's pure parts: colors, the pixel font's sizes, cells, cut corners and motion (the values are the app's)
#include "Test.h"

#include "ui/TerminalColors.h"
#include "ui/TerminalMath.h"

using namespace Ui;

namespace
{

ImU32 Rgb(unsigned rgb)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

}

TEST(TerminalLook, settingsHaveTheAppsValues)
{
    CHECK(AccentFromSetting("melon") == TerminalAccent::Melon);
    CHECK(AccentFromSetting("orange") == TerminalAccent::Orange);
    CHECK(AccentFromSetting("cyan") == TerminalAccent::Cyan);
    CHECK(AccentFromSetting("pink") == TerminalAccent::Pink);
    CHECK(AccentFromSetting("PINK") == TerminalAccent::Melon);
    CHECK(EffectsFromSetting("full") == TerminalEffects::Full);
    CHECK(EffectsFromSetting("low") == TerminalEffects::Low);
    CHECK(EffectsFromSetting("off") == TerminalEffects::Off);
    CHECK(EffectsFromSetting("") == TerminalEffects::Full);
}

TEST(TerminalLook, theAccentIsTheDarkThemesSelectionAndTheLightThemesRowFill)
{
    TerminalColors dark = MakeTerminalColors(true, TerminalAccent::Cyan), light = MakeTerminalColors(false, TerminalAccent::Cyan);
    CHECK(dark.Selected == Rgb(0x2EE6F0) && dark.RowTitle == Rgb(0x2EE6F0) && dark.RowFill == Rgb(0x121212));
    CHECK(light.Selected == Rgb(0x0A0A0A) && light.RowTitle == Rgb(0x0A0A0A) && light.RowFill == Rgb(0x2EE6F0));
    CHECK(light.Pressed == IM_COL32(0x0A, 0x0A, 0x0A, 0x1F));
}

TEST(TerminalLook, theMaterialRolesComeFromTheTerminalColors)
{
    for (bool isDark : {true, false})
    {
        TerminalColors c = MakeTerminalColors(isDark, TerminalAccent::Orange);
        Palette p = PaletteFrom(c);
        CHECK(p.Dark == isDark);
        CHECK(p.Surface == c.Ground && p.OnSurface == c.Text && p.OnSurfaceVariant == c.Dim);
        CHECK(p.Primary == c.Selected && p.PrimaryContainer == c.Accent);
        CHECK(p.SecondaryContainer == c.RowFill && p.OnSecondaryContainer == c.RowTitle);
        CHECK(p.Error == c.Danger);
        // the cards of the screens that still use the roles can be told from the ground
        CHECK(p.SurfaceContainerHigh != p.Surface);
    }
}

TEST(TerminalLook, onlyALightActiveRowGetsInkBoxes)
{
    TerminalColors dark = MakeTerminalColors(true, TerminalAccent::Melon), light = MakeTerminalColors(false, TerminalAccent::Melon);
    CHECK(RowInk(dark, true).Box == dark.Line && RowInk(light, false).Box == light.Line);
    CHECK(RowInk(light, true).Box == light.Ink && RowInk(light, true).BoxText == light.Ink);
    CHECK(RowInk(dark, true).Title == dark.Accent && RowInk(dark, false).Title == dark.Ink);
}

TEST(TerminalLook, thePixelFontSnapsToWholePixels)
{
    // 28, 42, 56 and 76 at 1280 x 720, then at 1920 x 1080
    CHECK_EQ(2, BigPixelsFor(28));
    CHECK_EQ(2, BigPixelsFor(42));
    CHECK_EQ(3, BigPixelsFor(56));
    CHECK_EQ(4, BigPixelsFor(76));
    CHECK_EQ(2, BigPixelsFor(28 * 1.5f));
    CHECK_EQ(3, BigPixelsFor(42 * 1.5f));
    CHECK_EQ(5, BigPixelsFor(56 * 1.5f));
    CHECK_EQ(6, BigPixelsFor(76 * 1.5f));
    CHECK_EQ(1, BigPixelsFor(1));
}

TEST(TerminalLook, aLineWithSmallLettersIsTaller)
{
    CHECK_EQ(12, BigBoxPixels("PAUSED 1"));
    CHECK_EQ(14, BigBoxPixels("Settings"));
    CHECK_EQ(14, BigBoxPixels("\xc3\xa9"));
}

TEST(TerminalLook, bigTextShrinksUntilItFits)
{
    auto width = [](int pixels) { return 50.f * pixels; };
    CHECK_EQ(4, FitBigPixels(4, 200, width));
    CHECK_EQ(3, FitBigPixels(4, 199, width));
    CHECK_EQ(1, FitBigPixels(9, 99, width));
    // the smallest size even where that doesn't fit
    CHECK_EQ(1, FitBigPixels(4, 10, width));
    CHECK_EQ(1, FitBigPixels(4, -5, width));
    // spacing that is rounded for each size can make a guess from the width too wide
    auto stepped = [](int pixels) { return 10.f * pixels + (pixels < 4 ? 15.f : 0.f); };
    CHECK_EQ(1, FitBigPixels(4, 30, stepped));
}

TEST(TerminalLook, linesAreAtLeastOnePixel)
{
    CHECK_EQ(1, WholeLine(0.3f));
    CHECK_EQ(1, WholeLine(1.4f));
    CHECK_EQ(2, WholeLine(1.5f));
}

TEST(TerminalLook, capitalsKeepAccentsAndOtherScripts)
{
    CHECK(UpperCase("Pok\xc3\xa9mon 2") == "POK\xc3\x89MON 2");
    CHECK(UpperCase("\xc3\x9f\xc3\xb7\xc3\xbf") == "SS\xc3\xb7\xc5\xb8");
    CHECK(UpperCase("\xc4\x8d\xc5\xbe\xc5\x82") == "\xc4\x8c\xc5\xbd\xc5\x81");
    CHECK(UpperCase("\xe3\x83\x9d\xe2\x80\xa6") == "\xe3\x83\x9d\xe2\x80\xa6");
    // a cut-off character stays as it is
    CHECK(UpperCase("a\xc3") == "A\xc3");
}

TEST(TerminalLook, cellsAreCappedAndOnlyFullAtTheEnd)
{
    CHECK_EQ(9, CellCount(9));
    CHECK_EQ(24, CellCount(100));
    CHECK_EQ(0, CellCount(-1));
    CHECK_EQ(0, LitCellCount(0, 100, 24));
    CHECK_EQ(1, LitCellCount(1, 100, 24));
    CHECK_EQ(12, LitCellCount(50, 100, 24));
    CHECK_EQ(23, LitCellCount(99, 100, 24));
    CHECK_EQ(24, LitCellCount(100, 100, 24));
}

TEST(TerminalLook, cellsFillTheWidthInWholePixels)
{
    for (int width : {10, 100, 101, 288, 431})
    {
        CellRow row = MakeCellRow(width, 24, 2);
        CHECK_EQ(0, row.Start(0));
        CHECK_EQ(width, row.Start(23) + row.CellWidth + (row.Gaps == 0 ? row.Leftover : 0));
        for (int cell = 1; cell < 24; cell++)
            CHECK(row.Start(cell) >= row.Start(cell - 1) + row.CellWidth);
    }
    CHECK_EQ(0, MakeCellRow(100, 0, 2).CellWidth);
}

TEST(TerminalLook, aSlidersEndsReachIn)
{
    CHECK_EQ(0, SliderStepAt(8, 216, 8, 10));
    CHECK_EQ(5, SliderStepAt(108, 216, 8, 10));
    CHECK_EQ(10, SliderStepAt(208, 216, 8, 10));
    CHECK_EQ(10, SliderStepAt(900, 216, 8, 10));
    CHECK_EQ(0, SliderStepAt(50, 216, 8, 0));
}

TEST(TerminalLook, cutCornersAreAt45Degrees)
{
    CutOutline plain = CutCorners(ImVec2(10, 20), ImVec2(110, 70), 0, 0);
    CHECK_EQ(4, plain.Count);
    CutOutline cut = CutCorners(ImVec2(10, 20), ImVec2(110, 70), 12, 8);
    CHECK_EQ(6, cut.Count);
    CHECK_NEAR(98, cut.Points[1].x, 0.01f);
    CHECK_NEAR(20, cut.Points[1].y, 0.01f);
    CHECK_NEAR(110, cut.Points[2].x, 0.01f);
    CHECK_NEAR(32, cut.Points[2].y, 0.01f);
    CHECK_NEAR(18, cut.Points[4].x, 0.01f);
    CHECK_NEAR(62, cut.Points[5].y, 0.01f);
    // a cut is never longer than the shorter side
    CutOutline large = CutCorners(ImVec2(0, 0), ImVec2(100, 50), 500, 0);
    CHECK_NEAR(50, large.Points[1].x, 0.01f);
    CHECK_EQ(0, CutCorners(ImVec2(0, 0), ImVec2(10, 10), 3, 3, 6).Count);
}

TEST(TerminalLook, widthsShareTheRoom)
{
    CHECK(ShareWidths({10, 30}, 60) == (std::vector<float> {20, 40}));
    CHECK(ShareWidths({50, 30}, 60) == (std::vector<float> {30, 30}));
    CHECK(ShareWidths({}, 60).empty());
}

TEST(TerminalLook, theEffectsSettingDecidesWhatMoves)
{
    for (MotionKind kind : {MotionKind::Shear, MotionKind::Print, MotionKind::Wipe, MotionKind::TintFade, MotionKind::Split})
    {
        CHECK(IsMotionAllowed(kind, TerminalEffects::Full));
        CHECK(!IsMotionAllowed(kind, TerminalEffects::Off));
        CHECK_NEAR(1, MotionProgress(kind, TerminalEffects::Off, 0), 0);
        CHECK_NEAR(0, MotionProgress(kind, TerminalEffects::Full, 0), 0.001f);
        CHECK_NEAR(1, MotionProgress(kind, TerminalEffects::Full, MotionMs(kind)), 0);
    }
    CHECK(IsMotionAllowed(MotionKind::Wipe, TerminalEffects::Low) && !IsMotionAllowed(MotionKind::Shear, TerminalEffects::Low));
}

TEST(TerminalLook, titlesSlipInStepsAndWipesEaseOut)
{
    CHECK_NEAR(0.25f, MotionProgress(MotionKind::Shear, TerminalEffects::Full, 50), 0.001f);
    CHECK_NEAR(0.25f, MotionProgress(MotionKind::Shear, TerminalEffects::Full, 89), 0.001f);
    CHECK_NEAR(0.5f, MotionProgress(MotionKind::Shear, TerminalEffects::Full, 91), 0.001f);
    float quarter = MotionProgress(MotionKind::Wipe, TerminalEffects::Full, 50), half = MotionProgress(MotionKind::Wipe, TerminalEffects::Full, 100);
    CHECK(quarter > 0.25f && half > quarter && half > 0.5f && half < 1);
}
