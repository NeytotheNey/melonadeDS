#include "SettingsPages.h"

#include <algorithm>
#include <cmath>

namespace Ui
{

namespace
{

constexpr float SIDE_MARGIN = 20; // SCREEN_MARGIN (Terminal.h)

}

// the open names are from when these were tabs, so scripts keep working
const SettingsPage SETTINGS_PAGES[SETTINGS_PAGE_COUNT] = {
    {SettingsPageId::Display, "video", "Play", "Display", "Renderer, resolution, filter",
        "M3 4h18v12H3zM12 16v4M7 20h10"},
    {SettingsPageId::Screens, "display", "Play", "Screens", "Layout, window, detached screens",
        "M5 3h14v7H5zM5 14h14v7H5z"},
    {SettingsPageId::Controls, "controls", "Play", "Controls", "Buttons and hotkeys, rumble",
        "M6 6h12l3 3v9h-3l-3-3H9l-3 3H3V9zM8.5 8.5v4M6.5 10.5h4", "M15 9.5h2v2h-2z"},
    {SettingsPageId::Audio, "audio", "Play", "Audio", "Volume, quality, microphone",
        "M3 9h4l5-4v14l-5-4H3zM16 9v6M20 6v12"},
    {SettingsPageId::Performance, "performance", "Play", "Performance", "JIT, fast-forward speed, overlay",
        "M5 19l-2-3v-5l5-6h8l5 6v5l-2 3M11 16l5-6"},
    {SettingsPageId::Library, "library", "Games and saves", "Game library", "Game folders",
        "M2 4h5v16H2zM7 8h5v12H7zM7 16h5M14.5 6l3.5-1 3.5 13.5-3.5 1z"},
    {SettingsPageId::Saves, "saves", "Games and saves", "Saves and rewind", "Save backups, rewind",
        "M4 4h13l3 3v13H4zM8 4v5h7V4M8 20v-6h8v6"},
    {SettingsPageId::RetroAchievements, "achievements", "Extras", "RetroAchievements", "Account, hardcore mode, indicators, game art",
        "M7 4h10v6l-3 4h-4l-3-4zM7 6H3v3l4 2M17 6h4v3l-4 2M12 14v6M7 20h10"},
    {SettingsPageId::Cheats, "cheats", "Extras", "Cheats", "Turn cheats on, import a database",
        "M3 21L14 10M16 3v10M11 8h10M5 4v4M3 6h4M19 16v4M17 18h4"},
    {SettingsPageId::Bios, "emulation", "System", "BIOS and firmware", "Console, firmware, custom BIOS",
        "M6 6h12v12H6zM10 10h4v4h-4zM9 6V2M15 6V2M9 22v-4M15 22v-4M6 9H2M6 15H2M22 9h-4M22 15h-4"},
    {SettingsPageId::Appearance, "appearance", "System", "Appearance", "Theme, accent, effects",
        "M3 3h14v6H3zM17 6h4v6H11v3M9 15h4v6H9z"},
};

int SettingsPageIndex(std::string_view openName)
{
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++)
    {
        if (openName == SETTINGS_PAGES[i].OpenName)
            return i;
    }
    return -1;
}

SettingsSizes::SettingsSizes(float width, float height)
{
    constexpr float kTwoSidesMinWidth = 520, kPageWithPreviewMinWidth = 560;
    constexpr float kPreviewCardMinHeight = 640, kPreviewCardWithResumeMinHeight = 800;
    IsTwoSides = width >= kTwoSidesMinWidth;
    MenuWidth = std::min(270.f, std::floor(width * 0.36f));
    Gap = IsTwoSides ? 16 : 12;
    PanelCut = IsTwoSides ? 24 : 20;
    PagePadding = IsTwoSides ? 14 : 8;
    PagePaddingVertical = IsTwoSides ? 12 : 14;
    HasPreviewColumn = IsTwoSides && width - 2 * SIDE_MARGIN - MenuWidth - 2 * Gap - SETTINGS_PREVIEW_WIDTH >= kPageWithPreviewMinWidth;
    HasPreviewCard = !IsTwoSides && height >= kPreviewCardMinHeight;
    HasResumeInCard = HasPreviewCard && height >= kPreviewCardWithResumeMinHeight;
}

}
