#include "TerminalColors.h"

namespace Ui
{

namespace
{

constexpr ImU32 Hex(unsigned rgb, unsigned alpha = 0xFF)
{
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
}

constexpr ImU32 Faded(ImU32 color, unsigned alpha)
{
    return (color & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
}

TerminalColors DarkColors(ImU32 accent)
{
    TerminalColors c {};
    c.Dark = true;
    c.Ground = Hex(0x000000);
    c.Ink = Hex(0xF0F0EA);
    c.Text = Hex(0xD6D6D0);
    c.Dim = Hex(0x9A9A93);
    c.Line = Hex(0x2E2E2E);
    c.CellOff = Hex(0x222222);
    c.Accent = accent;
    c.OnAccent = Hex(0x000000);
    c.Selected = accent;
    c.OnSelected = Hex(0x000000);
    c.SegmentLine = c.Line;
    c.SegmentText = c.Dim;
    c.Pressed = c.Line;
    c.RowFill = Hex(0x121212);
    c.RowBar = accent;
    c.RowTitle = accent;
    c.RowDetail = c.Dim;
    c.ResumeFill = accent;
    c.ResumeInk = Hex(0x000000);
    c.ResumeHatch = Hex(0x000000, 0x33);
    c.ShearInk = accent;
    c.ShearLeft = Hex(0x2EE6F0);
    c.ShearRight = Hex(0xFF3D6E);
    c.PictureEmpty = Hex(0x0C0C0C);
    c.Danger = Hex(0xFF3B3B);
    c.DsTag = Hex(0x2EE6F0);
    c.GbaTag = Hex(0xFF6B8A);
    return c;
}

TerminalColors LightColors(ImU32 accent)
{
    TerminalColors c {};
    c.Dark = false;
    c.Ground = Hex(0xF6F6F1);
    c.Ink = Hex(0x0A0A0A);
    c.Text = c.Ink;
    c.Dim = Hex(0x55554F);
    c.Line = Hex(0xBDBDB5);
    c.CellOff = Hex(0xD4D4CC);
    c.Accent = accent;
    c.OnAccent = c.Ink;
    c.Selected = c.Ink;
    c.OnSelected = c.Ground;
    c.SegmentLine = c.Ink;
    c.SegmentText = c.Ink;
    c.Pressed = Faded(c.Ink, 0x1F);
    c.RowFill = accent;
    c.RowBar = c.Ink;
    c.RowTitle = c.Ink;
    c.RowDetail = c.Ink;
    c.ResumeFill = c.Ink;
    c.ResumeInk = accent;
    c.ResumeHatch = Faded(accent, 0x4D);
    c.ShearInk = c.Ink;
    c.ShearLeft = Hex(0x2EE6F0);
    c.ShearRight = Hex(0xFF3D6E);
    c.PictureEmpty = Hex(0xE4E4DC);
    c.Danger = Hex(0xD3202F);
    c.DsTag = Hex(0x00707A);
    c.GbaTag = Hex(0xB3123F);
    return c;
}

// The light colors on manila paper: warm lines and empty cells, and darker red and teal, as the paper is darker than the light ground
TerminalColors ManilaColors(ImU32 accent)
{
    TerminalColors c = LightColors(accent);
    c.Ground = Hex(0xF1DFAE);
    c.Line = Hex(0xB8A878);
    c.CellOff = Hex(0xD0BF8E);
    c.OnSelected = c.Ground;
    c.PictureEmpty = Hex(0xE2D09C);
    c.Danger = Hex(0xB81926);
    c.DsTag = Hex(0x00666F);
    return c;
}

}

TerminalAccent AccentFromSetting(const std::string& value)
{
    return value == "orange" ? TerminalAccent::Orange : value == "cyan" ? TerminalAccent::Cyan : value == "pink" ? TerminalAccent::Pink
        : TerminalAccent::Melon;
}

TerminalEffects EffectsFromSetting(const std::string& value)
{
    return value == "low" ? TerminalEffects::Low : value == "off" ? TerminalEffects::Off : TerminalEffects::Full;
}

ImU32 AccentColor(TerminalAccent accent)
{
    switch (accent)
    {
    case TerminalAccent::Orange: return Hex(0xFFA133);
    case TerminalAccent::Cyan: return Hex(0x2EE6F0);
    case TerminalAccent::Pink: return Hex(0xFF5C86);
    default: return Hex(0xC8FF2E);
    }
}

TerminalColors MakeTerminalColors(bool dark, TerminalAccent accent, bool manila)
{
    ImU32 fill = AccentColor(accent);
    return dark ? DarkColors(fill) : manila ? ManilaColors(fill) : LightColors(fill);
}

// As the app's terminalColorScheme, but the focus fill is SecondaryContainer here, and the light theme's cards aren't the ground
Palette PaletteFrom(const TerminalColors& c)
{
    ImU32 raised = c.Dark ? c.RowFill : c.PictureEmpty;
    Palette p;
    p.Dark = c.Dark;
    p.Primary = p.Secondary = p.Tertiary = c.Selected;
    p.OnPrimary = p.OnSecondary = p.OnTertiary = c.OnSelected;
    p.PrimaryContainer = p.TertiaryContainer = c.Accent;
    p.OnPrimaryContainer = p.OnTertiaryContainer = c.OnAccent;
    p.InversePrimary = c.Dark ? c.Ground : c.Accent;
    p.SecondaryContainer = c.RowFill;
    p.OnSecondaryContainer = c.RowTitle;
    p.Error = p.ErrorContainer = c.Danger;
    p.OnError = p.OnErrorContainer = c.Ground;
    p.Background = p.Surface = c.Ground;
    p.OnBackground = p.OnSurface = c.Text;
    p.SurfaceVariant = c.CellOff;
    p.OnSurfaceVariant = c.Dim;
    p.InverseSurface = c.Ink;
    p.InverseOnSurface = c.Ground;
    p.Outline = c.Dim;
    p.OutlineVariant = c.Line;
    p.SurfaceDim = p.SurfaceContainerLowest = p.SurfaceContainerLow = c.Ground;
    p.SurfaceBright = p.SurfaceContainer = p.SurfaceContainerHigh = raised;
    p.SurfaceContainerHighest = c.CellOff;
    p.Scrim = Hex(0x000000);
    return p;
}

RowInk::RowInk(const TerminalColors& c, bool active)
{
    // only the light theme fills the row with the accent, where the pale line and dim text would vanish
    bool onFill = active && !c.Dark;
    Title = active ? c.RowTitle : c.Ink;
    Detail = active ? c.RowDetail : c.Dim;
    Value = c.Ink;
    Box = onFill ? c.Ink : c.Line;
    BoxText = onFill ? c.Ink : c.Dim;
    Selected = c.Selected;
    OnSelected = c.OnSelected;
    Pressed = c.Pressed;
    CellOff = onFill ? Faded(c.Ink, 0x33) : c.CellOff;
}

}
