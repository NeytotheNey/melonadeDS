// The Terminal look's pure parts: colors, the pixel font's sizes, cells, cut corners and motion (the values are the app's)
#include "Test.h"

#include "Controls.h"
#include "ui/TerminalColors.h"
#include "ui/TerminalMath.h"

#include <cmath>

using namespace Ui;

namespace
{

ImU32 Rgb(unsigned rgb)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

enum class PressBy { Mouse, Enter, Button };

// item 7 pressed by [by] in frame 1 at time 10, then held
ItemPress Pressed(PressBy by)
{
    ItemPress press;
    PressInput input;
    input.Item = 7;
    input.IsByMouse = by == PressBy::Mouse;
    input.IsEnterNew = by == PressBy::Enter;
    input.IsConfirmNew = by == PressBy::Button;
    input.IsActivated = input.IsActive = input.IsHovered = input.IsFocused = input.IsEnterDown = true;
    input.Now = 10;
    input.Frame = 1;
    press.Update(input);
    return press;
}

float Contrast(ImU32 a, ImU32 b)
{
    auto luminance = [](ImU32 color)
    {
        auto part = [color](int shift)
        {
            float v = ((color >> shift) & 0xFF) / 255.f;
            return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
        };
        return 0.2126f * part(IM_COL32_R_SHIFT) + 0.7152f * part(IM_COL32_G_SHIFT) + 0.0722f * part(IM_COL32_B_SHIFT);
    };
    float x = luminance(a) + 0.05f, y = luminance(b) + 0.05f;
    return x > y ? x / y : y / x;
}

PressInput Later(int frame, double seconds, bool isDown, bool isHovered = true)
{
    PressInput input;
    input.Item = 7;
    input.IsActive = input.IsEnterDown = isDown;
    input.IsHovered = isHovered;
    input.IsFocused = true;
    input.Now = 10 + seconds;
    input.Frame = frame;
    return input;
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

TEST(TerminalLook, manilaIsTheLightThemeOnAnotherGround)
{
    TerminalColors light = MakeTerminalColors(false, TerminalAccent::Pink), manila = MakeTerminalColors(false, TerminalAccent::Pink, true);
    CHECK(light.Ground == Rgb(0xF6F6F1) && manila.Ground == Rgb(0xF1DFAE) && manila.OnSelected == manila.Ground);
    CHECK(!manila.Dark && manila.Ink == light.Ink && manila.RowFill == light.RowFill);
    // the screens that are always dark
    CHECK(MakeTerminalColors(true, TerminalAccent::Pink, true).Ground == Rgb(0x000000));
}

TEST(TerminalLook, textOnTheGroundIsReadable)
{
    for (const TerminalColors& c : {MakeTerminalColors(true, TerminalAccent::Melon), MakeTerminalColors(false, TerminalAccent::Melon),
            MakeTerminalColors(false, TerminalAccent::Melon, true)})
    {
        for (ImU32 text : {c.Ink, c.Text, c.Dim, c.SegmentText, c.Danger, c.DsTag, c.GbaTag})
            CHECK(Contrast(text, c.Ground) >= 4.5f);
    }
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

TEST(TerminalLook, aLabelTakesTheLargestSizeThatFits)
{
    // RETROACHIEVEMENTS in the mono font, whose letters are 0.45 of ImGui's size wide
    auto width = [](int size) { return 17 * std::round(size * 0.45f); };
    CHECK_EQ(18, FitTextPixels(18, 136, width));
    CHECK_EQ(16, FitTextPixels(18, 121, width));
    CHECK_EQ(1, FitTextPixels(18, -5, width));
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

TEST(MenuKeys, xClearsOnlyWhereTheScreenTakesIt)
{
    using Frontend::MenuAction;
    CHECK(Frontend::MenuLetterAction(SDLK_x, 0, false) == MenuAction::None);
    CHECK(Frontend::MenuLetterAction(SDLK_x, 0, true) == MenuAction::Clear);
    CHECK(Frontend::MenuKeyAction(SDLK_x) == MenuAction::None);
    CHECK(Frontend::MenuKeyAction(SDLK_DELETE) == MenuAction::Clear);
}

TEST(MenuKeys, lettersWithAModifierAreNotTheMenus)
{
    using Frontend::MenuAction;
    CHECK(Frontend::MenuLetterAction(SDLK_y, 0, false) == MenuAction::Extra);
    CHECK(Frontend::MenuLetterAction(SDLK_i, KMOD_LSHIFT, false) == MenuAction::Details);
    CHECK(Frontend::MenuLetterAction(SDLK_m, KMOD_CAPS | KMOD_NUM, false) == MenuAction::Menu);
    for (SDL_Keycode key : {SDLK_x, SDLK_y, SDLK_i, SDLK_m})
    {
        for (int modifier : {KMOD_LCTRL, KMOD_RCTRL, KMOD_LALT, KMOD_RALT, KMOD_LGUI, KMOD_RGUI})
            CHECK(Frontend::MenuLetterAction(key, (Uint16)modifier, true) == MenuAction::None);
    }
}

TEST(ItemPress, aPressIsShortWhenLetGoAndLongOnceWhenHeld)
{
    for (PressBy by : {PressBy::Mouse, PressBy::Enter, PressBy::Button})
    {
        ItemPress tapped = Pressed(by);
        CHECK(tapped.Update(Later(2, 0.1, true)) == PressKind::None);
        CHECK(tapped.Update(Later(3, 0.2, false)) == PressKind::Short);
        CHECK(tapped.Update(Later(4, 0.3, false)) == PressKind::None);
        ItemPress held = Pressed(by);
        CHECK(held.Update(Later(2, 0.6, true)) == PressKind::Long);
        CHECK(held.Update(Later(3, 0.7, true)) == PressKind::None);
        CHECK(held.Update(Later(4, 0.8, false)) == PressKind::None);
    }
}

TEST(ItemPress, aPressOfAnItemThatWasAwayIsDropped)
{
    // not drawn in frame 2
    ItemPress away = Pressed(PressBy::Button);
    CHECK(away.Update(Later(3, 0.2, false)) == PressKind::None);
    CHECK(!away.IsHeld(7));
    ItemPress awayHeld = Pressed(PressBy::Button);
    CHECK(awayHeld.Update(Later(3, 0.6, true)) == PressKind::None);
    CHECK(awayHeld.Update(Later(4, 0.7, false)) == PressKind::None);
    // dropped by a screen that opened or closed
    ItemPress dropped = Pressed(PressBy::Enter);
    dropped.Drop();
    CHECK(dropped.Update(Later(2, 0.1, false)) == PressKind::None);
}

TEST(ItemPress, aButtonPressIsItsOwnWhileEnterIsHeld)
{
    ItemPress press = Pressed(PressBy::Button);
    PressInput letGo = Later(2, 0.1, false);
    letGo.IsEnterDown = true;
    CHECK(press.Update(letGo) == PressKind::Short);
}

TEST(ItemPress, aKeyHeldSinceBeforeDoesNotPressAnItem)
{
    ItemPress press;
    PressInput input = Later(1, 0, true);
    input.IsActivated = true;
    CHECK(press.Update(input) == PressKind::None);
    CHECK(!press.IsHeld(7));
}

TEST(ItemPress, theMouseHasToBeOnTheItem)
{
    ItemPress left = Pressed(PressBy::Mouse);
    CHECK(left.Update(Later(2, 0.6, true, false)) == PressKind::None);
    // coming back doesn't bring the press back
    CHECK(left.Update(Later(3, 0.7, true)) == PressKind::None);
    CHECK(left.Update(Later(4, 0.8, false)) == PressKind::None);
    // a controller's press doesn't care where the pointer is
    ItemPress button = Pressed(PressBy::Button);
    CHECK(button.Update(Later(2, 0.6, true, false)) == PressKind::Long);
}

TEST(ItemPress, aHeldKeyDoesNotPressAnItemTheFocusLeft)
{
    for (PressBy by : {PressBy::Enter, PressBy::Button})
    {
        ItemPress press = Pressed(by);
        PressInput moved = Later(2, 0.1, false);
        moved.IsFocused = false;
        CHECK(press.Update(moved) == PressKind::None);
        CHECK(!press.IsHeld(7));
    }
    // a click leaves the focus where it was
    ItemPress click = Pressed(PressBy::Mouse);
    PressInput letGo = Later(2, 0.1, false);
    letGo.IsFocused = false;
    CHECK(click.Update(letGo) == PressKind::Short);
}

TEST(TerminalLook, aMotionRunsFromTheFirstFrameThatAsks)
{
    MotionTimer timer;
    CHECK(timer.ElapsedMs(100) > 1e6);
    timer.Start();
    // the menus were idle for 20 seconds
    CHECK_NEAR(0, (float)timer.ElapsedMs(120), 0);
    CHECK_NEAR(50, (float)timer.ElapsedMs(120.05), 0.01f);
    timer.Start();
    CHECK_NEAR(0, (float)timer.ElapsedMs(130), 0);
}
