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
    {SettingsPageId::Display, "video", "Play", "Display", "Renderer, resolution, filter"},
    {SettingsPageId::Screens, "display", "Play", "Screens", "Layout, window, detached screens"},
    {SettingsPageId::Controls, "controls", "Play", "Controls", "Buttons and hotkeys, rumble"},
    {SettingsPageId::Audio, "audio", "Play", "Audio", "Volume, quality, microphone"},
    {SettingsPageId::Performance, "performance", "Play", "Performance", "JIT, fast-forward speed, overlay"},
    {SettingsPageId::Library, "library", "Games and saves", "Game library", "Game folders"},
    {SettingsPageId::Saves, "saves", "Games and saves", "Saves and rewind", "Save folder, backups, rewind"},
    {SettingsPageId::RetroAchievements, "achievements", "Extras", "RetroAchievements", "Account, hardcore mode, indicators, game art"},
    {SettingsPageId::Cheats, "cheats", "Extras", "Cheats", "Turn cheats on, import a database"},
    {SettingsPageId::Bios, "emulation", "System", "BIOS and firmware", "Console, firmware, custom BIOS"},
    {SettingsPageId::Appearance, "appearance", "System", "Appearance", "Theme, accent, effects"},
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
