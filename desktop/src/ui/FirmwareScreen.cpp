// Settings > BIOS and firmware > Internal firmware settings: the player the generated firmware tells games about, and its MAC address.
#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "SPI_Firmware.h"

#include "FirmwareProfile.h"
#include "PauseMenu.h"
#include "Screens.h"
#include "Settings.h"
#include "SettingsRows.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float PAGE_WIDTH = 860;

struct Language { int Value; const char* Name; };
const Language LANGUAGES[] = {{1, "English"}, {2, "French"}, {3, "German"}, {4, "Italian"}, {5, "Spanish"}, {0, "Japanese"}};
// in the order of the firmware's color numbers
const char* const COLORS[Frontend::FIRMWARE_COLORS] = {"Gray", "Brown", "Red", "Pink", "Orange", "Yellow", "Lime", "Green", "Dark green",
    "Turquoise", "Light blue", "Blue", "Dark blue", "Purple", "Violet", "Fuchsia"};
const char* const MONTHS[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};

class FirmwareScreen : public Screen
{
public:
    const char* Id() const override { return "settings/emulation/firmware"; }
    bool ShowsCovered() const override { return true; }

    void Draw(App& app) override
    {
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        if (ScreenHeader(app, "Internal firmware settings", true))
            app.Pop();
        // opened or back on top: the focus is about to move
        if (WantFocus)
            IgnoreHeldSideways();
        StoreTypedText(app);
        float width = std::min(size.x - 2 * app.Px(SCREEN_MARGIN), app.Px(PAGE_WIDTH)), x = Snap(app, win.x + (size.x - width) / 2);
        float y = win.y + app.Px(HEADER_HEIGHT);
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##rows", ImVec2(width, std::max(win.y + size.y - FooterHeight(app) - app.Px(10) - y, 1.f)), ImGuiChildFlags_NavFlattened);
        IsAdjustFocused = false;
        DrawRows(app);
        ImGui::EndChild();
        ImGui::PopStyleVar();
        FooterHints(app, {{"\xe2\x80\xb9 \xe2\x80\xba", "Adjust", IsAdjustFocused}, {"A|Enter", "Select"}, {"B|Esc", "Back"}}, app.Terminal().Ground);
    }

private:
    static void Change(App& app, const char* key, const picojson::value& value)
    {
        Host& host = app.GetHost();
        if (!host.ChangeSetting(key, value) && host.GameRunning && host.GameRunning())
            app.Toast("Applies the next time a game starts");
    }

    // the text typed on the keyboard, stored once it closes; an empty nickname is the default one again
    void StoreTypedText(App& app)
    {
        if (!TypedKey || app.KeyboardOpen())
            return;
        const char* key = std::exchange(TypedKey, nullptr);
        std::string text = Frontend::CutFirmwareText(Buffer, TypedMax);
        if (text != TypedFrom)
            Change(app, key, picojson::value(text));
    }

    void TextRow(App& app, const char* key, const char* title, const std::string& value, size_t maxUnits, bool isDefault)
    {
        if (!DetailRow(app, key, 0, title, value.empty() ? "Not set" : value.c_str(), isDefault))
            return;
        TypedKey = key;
        TypedMax = maxUnits;
        TypedFrom = Buffer = value;
        app.OpenKeyboard(&Buffer, title, maxUnits);
    }

    // the new index or -1
    int Selector(App& app, const char* id, const char* title, const std::vector<std::string>& names, int index)
    {
        int picked = SelectorRow(app, id, title, nullptr, names, index);
        IsAdjustFocused |= ImGui::IsItemFocused();
        return picked;
    }

    void DrawBirthday(App& app, const Frontend::FirmwareProfile& profile)
    {
        std::vector<std::string> months(std::begin(MONTHS), std::end(MONTHS)), days;
        for (int day = 1; day <= Frontend::DaysInMonth(profile.BirthdayMonth); day++)
            days.push_back(std::to_string(day));
        int month = Selector(app, "##month", "Birthday month", months, profile.BirthdayMonth - 1);
        int day = Selector(app, "##day", "Birthday day", days, profile.BirthdayDay - 1);
        if (month < 0 && day < 0)
            return;
        int newMonth = month < 0 ? profile.BirthdayMonth : month + 1;
        int newDay = std::min(day < 0 ? profile.BirthdayDay : day + 1, Frontend::DaysInMonth(newMonth));
        Change(app, "firmware_settings_birthday", picojson::value(Frontend::BirthdayText(newDay, newMonth)));
    }

    void DrawRows(App& app)
    {
        Frontend::FirmwareProfile profile = Frontend::ReadFirmwareProfile(*app.GetHost().Settings);
        SectionLabel(app, "Player");
        TextRow(app, "firmware_settings_nickname", "Nickname", profile.Nickname, MelonDSAndroid::FIRMWARE_NICKNAME_LENGTH, true);
        TextRow(app, "firmware_settings_message", "Message", profile.Message, MelonDSAndroid::FIRMWARE_MESSAGE_LENGTH, false);
        std::vector<std::string> languages;
        int index = 0;
        for (const Language& language : LANGUAGES)
        {
            if (language.Value == profile.Language)
                index = (int)languages.size();
            languages.push_back(language.Name);
        }
        int picked = Selector(app, "firmware_settings_language", "Language", languages, index);
        if (picked >= 0)
            Change(app, "firmware_settings_language", picojson::value(std::to_string(LANGUAGES[picked].Value)));
        picked = Selector(app, "firmware_settings_colour", "Favorite color", std::vector<std::string>(std::begin(COLORS), std::end(COLORS)), profile.Color);
        if (picked >= 0)
            Change(app, "firmware_settings_colour", picojson::value((double)picked));
        DrawBirthday(app, profile);

        SectionLabel(app, "Network");
        if (ToggleRow(app, "internal_randomize_mac_address", 0, "Randomize MAC address", "A random MAC address at every start. Some games may think they "
                "run on a different system, which can break time based events", profile.RandomizesMac))
            Change(app, "internal_randomize_mac_address", picojson::value(!profile.RandomizesMac));
        if (DetailRow(app, "internal_mac_address", 0, "MAC address", profile.RandomizesMac ? "A new one at every start"
                : profile.MacAddress.empty() ? DefaultMac().c_str() : profile.MacAddress.c_str(), false, !profile.RandomizesMac))
            AskNewMac(app);
        NoteText(app, "For the internal firmware: with a firmware dump of your own, the DS's own settings menu changes them. "
                      "Everything here applies when a game starts.");
    }

    static std::string DefaultMac()
    {
        const melonDS::MacAddress& mac = melonDS::DEFAULT_MAC;
        char text[18];
        snprintf(text, sizeof(text), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        return text;
    }

    static void AskNewMac(App& app)
    {
        QuestionSpec question;
        question.Id = "settings/emulation/firmware/mac";
        question.Title = "Generate a new MAC address?";
        question.Body = "Games will think they are running on a different system.";
        question.Yes = "Generate new";
        question.No = "Cancel";
        question.Accept = [](App& app) { Change(app, "internal_mac_address", picojson::value(Frontend::RandomMacAddress())); };
        app.Push(MakeQuestionScreen(std::move(question)));
    }

    const char* TypedKey = nullptr;
    size_t TypedMax = 0;
    std::string TypedFrom, Buffer;
    bool IsAdjustFocused = false;
};

}

std::unique_ptr<Screen> MakeFirmwareScreen()
{
    return std::make_unique<FirmwareScreen>();
}

}
