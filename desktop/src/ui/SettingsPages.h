// The settings' pages and where Settings puts its parts, as the app's pref_main.xml and SettingsSizes.kt; no ImGui, so the tests build it
#pragma once

#include <string_view>

namespace Ui
{

enum class SettingsPageId { Display, Screens, Controls, Audio, Performance, Library, Saves, RetroAchievements, Cheats, Bios, Appearance };

struct SettingsPage
{
    SettingsPageId Id;
    const char* OpenName;    // --open settings/NAME and the log
    const char* Group;       // the menu's label over the pages that share it
    const char* Name;
    const char* Summary;
    const char* Icon;        // its lines and a filled part, as SVG paths (LineIcon.h)
    const char* IconFill = nullptr;
};

constexpr int SETTINGS_PAGE_COUNT = 11;
// in the menu's order
extern const SettingsPage SETTINGS_PAGES[SETTINGS_PAGE_COUNT];
// the index of the page [openName] opens, or -1
int SettingsPageIndex(std::string_view openName);

// Where the parts go in a window of [width] x [height] reference pixels
struct SettingsSizes
{
    SettingsSizes(float width, float height);

    // the menu beside the open page, else one of them at a time
    bool IsTwoSides;
    float MenuWidth;
    float Gap, PanelCut, PagePadding, PagePaddingVertical;
    // the Appearance page's preview: beside the page, or over it in a narrow window, with RESUME when that's tall
    bool HasPreviewColumn, HasPreviewCard, HasResumeInCard;
};
constexpr float SETTINGS_PREVIEW_WIDTH = 300;

}
