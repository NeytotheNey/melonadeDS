// The settings' pages and the places of their parts (the sizes are the app's SettingsSizes.kt)
#include "Test.h"

#include <string>

#include "ui/SettingsPages.h"

using namespace Ui;

TEST(SettingsPages, everyNameOpensItsPage)
{
    CHECK(SETTINGS_PAGES[SettingsPageIndex("video")].Id == SettingsPageId::Display);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("display")].Id == SettingsPageId::Screens);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("emulation")].Id == SettingsPageId::Bios);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("audio")].Id == SettingsPageId::Audio);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("controls")].Id == SettingsPageId::Controls);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("library")].Id == SettingsPageId::Library);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("saves")].Id == SettingsPageId::Saves);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("achievements")].Id == SettingsPageId::RetroAchievements);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("cheats")].Id == SettingsPageId::Cheats);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("performance")].Id == SettingsPageId::Performance);
    CHECK(SETTINGS_PAGES[SettingsPageIndex("appearance")].Id == SettingsPageId::Appearance);
    CHECK(SettingsPageIndex("") == -1);
    CHECK(SettingsPageIndex("Display") == -1);
}

TEST(SettingsPages, theMenuShowsEachGroupOnce)
{
    for (int i = 0; i < SETTINGS_PAGE_COUNT; i++)
    {
        CHECK(SettingsPageIndex(SETTINGS_PAGES[i].OpenName) == i);
        for (int j = i + 2; j < SETTINGS_PAGE_COUNT; j++)
        {
            bool isSplit = std::string(SETTINGS_PAGES[i].Group) == SETTINGS_PAGES[j].Group
                && std::string(SETTINGS_PAGES[j - 1].Group) != SETTINGS_PAGES[j].Group;
            CHECK(!isSplit);
        }
    }
}

TEST(SettingsPages, theMenuIsBesideThePageFrom520)
{
    CHECK(!SettingsSizes(519, 760).IsTwoSides);
    CHECK(SettingsSizes(520, 760).IsTwoSides);
    CHECK(SettingsSizes(520, 760).MenuWidth == 187);
    CHECK(SettingsSizes(1280, 720).MenuWidth == 270);
}

TEST(SettingsPages, thePreviewShowsWhereThePageKeepsItsWidth)
{
    CHECK(SettingsSizes(1280, 720).HasPreviewColumn);
    CHECK(SettingsSizes(1202, 720).HasPreviewColumn);
    CHECK(!SettingsSizes(1201, 720).HasPreviewColumn);
    CHECK(!SettingsSizes(1280, 720).HasPreviewCard);
    CHECK(SettingsSizes(480, 760).HasPreviewCard && !SettingsSizes(480, 760).HasResumeInCard);
    CHECK(SettingsSizes(480, 800).HasResumeInCard);
    CHECK(!SettingsSizes(480, 600).HasPreviewCard);
}
