// The pause menu's save slots: their cards, what saving, loading and deleting do, and the States tab.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>

#include "PauseLayout.h"
#include "PauseMenu.h"
#include "Settings.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

using Frontend::SaveSlots;

constexpr float MODE_WIDTH = 104, MODE_HEIGHT = 44, MODE_GAP = 6;
constexpr float RESTING_PICTURE_ALPHA = 0.75f;
constexpr float DISABLED = 0.4f;
constexpr float NAME_GAP = 6;

time_t TimeOf(const SaveSlots::Slot& slot)
{
    using FileTime = std::filesystem::file_time_type;
    auto time = std::chrono::file_clock::to_sys(FileTime(FileTime::duration(slot.Stamp)));
    return std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(time));
}

std::string CardName(int number)
{
    return number == 0 ? "QUICK" : "SLOT " + std::to_string(number);
}

// Save or Load over the grid; true when chosen
bool ModeSegment(App& app, const char* id, const char* text, bool isPicked, bool isDefault)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + app.Px(MODE_WIDTH), pos.y + app.Px(MODE_HEIGHT));
    bool pressed = ImGui::InvisibleButton(id, ImVec2(max.x - pos.x, max.y - pos.y), ImGuiButtonFlags_EnableNav);
    app.TrackFocus(isDefault);
    bool focused = ImGui::IsItemFocused(), lit = focused || ImGui::IsItemActive() || ImGui::IsItemHovered();
    ImU32 ink = isPicked ? c.OnSelected : lit ? c.Ink : c.SegmentText;
    BoxAt(app, pos, max, {isPicked ? c.Selected : 0, isPicked ? c.Selected : c.SegmentLine});
    if (focused)
        BoxAt(app, pos, max, {0, ink, 2, isPicked ? 4.f : 0.f});
    ImVec2 size = LabelSize(app, MONO_13, text);
    LabelAt(app, MONO_13, ImVec2((pos.x + max.x - size.x) / 2, (pos.y + max.y - size.y) / 2), ink, text);
    return pressed;
}

}

bool IsHardcore(App& app)
{
    Host& host = app.GetHost();
    return host.HardcoreSession && host.HardcoreSession();
}

bool RefusesWithOthers(App& app)
{
    Host& host = app.GetHost();
    if (!host.PlayingWithOthers || !host.PlayingWithOthers())
        return false;
    app.Toast(NOT_WITH_OTHERS);
    return true;
}

// ---- the slots

PauseSlots::PauseSlots()
{
    Entries.resize(SaveSlots::kCount);
    for (int i = 0; i < SaveSlots::kCount; i++)
        Entries[i].Slot.Number = i;
}

void PauseSlots::Update(App& app, bool mayWait)
{
    if (app.SlotChanges() != SeenChanges)
        IsStale = true;
    if (!IsStale || app.Busy)
        return;
    if (mayWait)
        app.KeepMoving();
    else
        List(app);
}

void PauseSlots::List(App& app)
{
    IsStale = false;
    Listed = true;
    SeenChanges = app.SlotChanges();
    Files = app.GetHost().SlotFileNames ? app.GetHost().SlotFileNames() : "";
    std::vector<SaveSlots::Slot> slots = app.GetHost().ListSlots ? app.GetHost().ListSlots() : std::vector<SaveSlots::Slot>();
    time_t now = time(nullptr);
    for (SaveSlots::Slot& slot : slots)
    {
        if (slot.Number < 0 || slot.Number >= (int)Entries.size())
            continue;
        Entry& entry = Entries[slot.Number];
        entry = {};
        entry.Slot = std::move(slot);
        if (!entry.Slot.Exists)
            continue;
        entry.Date = SlotDate(TimeOf(entry.Slot), now, false);
        entry.BriefDate = SlotDate(TimeOf(entry.Slot), now, true);
        if (entry.Slot.Screenshot.empty())
            continue;
        entry.Picture = Frontend::PathToUtf8(entry.Slot.Screenshot);
        std::error_code error;
        entry.PictureStamp = (uint64_t)std::filesystem::last_write_time(entry.Slot.Screenshot, error).time_since_epoch().count();
    }
}

int PauseSlots::Newest() const
{
    const SaveSlots::Slot* newest = nullptr;
    for (const Entry& entry : Entries)
    {
        if (entry.Slot.Exists && (!newest || entry.Slot.Stamp > newest->Stamp))
            newest = &entry.Slot;
    }
    return newest ? newest->Number : 0;
}

bool PauseSlots::DateFits(App& app, float width, SlotDates dates)
{
    // the longest name, and the longest date of the kind
    const char* longest = dates == SlotDates::Full ? "SLOT 812/24 12:00 PM" : "SLOT 812:00 PM";
    return TextSize(app, app.Mono, MONO_12, longest).x + app.Px(2 * SLOT_PADDING + 10 + NAME_GAP) + 1 <= width;
}

float PauseSlots::LabelHeight(int lines)
{
    return 3 * SLOT_PADDING + 6 + lines * MONO_12;
}

void PauseSlots::DrawPicture(App& app, const Entry& entry, ImVec2 min, ImVec2 max, ImU32 tint)
{
    int width = 0, height = 0;
    GLuint texture = entry.Picture.empty() ? 0 : app.ArtTexture(entry.Picture, entry.PictureStamp, true, width, height);
    if (!texture)
        return;
    float shown = 1;
    if (entry.Slot.Number == Newest())
    {
        if (!HasPrinted)
            Print.Start(app);
        HasPrinted = true;
        shown = Print.Progress(app);
    }
    // the whole picture in its own shape
    float scale = std::min((max.x - min.x) / width, (max.y - min.y) / height);
    ImVec2 size(width * scale, height * scale);
    ImVec2 a = Snap(app, ImVec2((min.x + max.x - size.x) / 2, (min.y + max.y - size.y) / 2));
    ImGui::GetWindowDrawList()->AddImage(ImTextureRef((ImTextureID)(intptr_t)texture), a, Snap(app, ImVec2(a.x + size.x, a.y + size.y * shown)),
        ImVec2(0, 0), ImVec2(1, shown), tint);
}

SlotCardResult PauseSlots::Card(App& app, const SlotCardSpec& spec)
{
    const TerminalColors& c = app.Terminal();
    const Entry& entry = Entries[spec.Number];
    SlotCardResult result;
    ImVec2 pos = ImGui::GetCursorScreenPos(), max(pos.x + spec.Size.x, pos.y + spec.Size.y);
    ImGui::BeginDisabled(!spec.Enabled);
    ImGui::PushID(spec.Number);
    result.Pressed = ImGui::InvisibleButton("##slot", spec.Size, ImGuiButtonFlags_EnableNav);
    ImGui::PopID();
    ImGui::EndDisabled();
    app.TrackFocus(spec.IsDefault);
    if (spec.CanHold && spec.Enabled)
    {
        PressKind press = HoldPress(app);
        result.Pressed = press == PressKind::Short;
        result.LongPressed = press == PressKind::Long;
    }
    result.Focused = ImGui::IsItemFocused();
    bool active = result.Focused || ImGui::IsItemActive(), isHovered = ImGui::IsItemHovered();
    float alpha = spec.Enabled ? 1 : DISABLED;
    BoxAt(app, pos, max, {0, WithAlpha(active ? c.RowBar : isHovered ? c.Dim : c.Line, alpha), active ? 2.f : 1.f});

    bool isBusy = app.Busy && spec.Number == BusySlot;
    // until the slots are listed, a date's place stays blank, as "Empty" would claim something
    std::string date = !Listed ? "" : !entry.Slot.Exists ? "EMPTY" : spec.Dates == SlotDates::Brief ? entry.BriefDate : entry.Date;
    if (spec.Dates == SlotDates::None)
        date.clear();
    // a narrow card has no room for the time even in a line of its own
    if (TextSize(app, app.Mono, MONO_12, date.c_str()).x > spec.Size.x - app.Px(4 * SLOT_PADDING))
        date = entry.BriefDate;
    if (isBusy)
        date = "\xe2\x80\xa6";
    std::string name = CardName(spec.Number);
    float padding = app.Px(SLOT_PADDING), line = FontPx(app, app.Mono, MONO_12), left = pos.x + 2 * padding, right = max.x - 2 * padding;
    float dateWidth = TextSize(app, app.Mono, MONO_12, date.c_str()).x;
    bool isTwoLines = !date.empty() && TextSize(app, app.Mono, MONO_12, name.c_str()).x + app.Px(NAME_GAP) + dateWidth > right - left;
    float strip = (isTwoLines ? 2 : 1) * line + app.Px(6);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2 stripMin = Snap(app, ImVec2(pos.x + padding, max.y - padding - strip)), stripMax = Snap(app, ImVec2(max.x - padding, max.y - padding));
    ImVec2 pictureMin = Snap(app, ImVec2(pos.x + padding, pos.y + padding)), pictureMax(stripMax.x, Snap(app, stripMin.y - padding));
    FillAt(draw, pictureMin, pictureMax, WithAlpha(c.PictureEmpty, alpha));
    if (pictureMax.y > pictureMin.y)
        DrawPicture(app, entry, pictureMin, pictureMax, WithAlpha(IM_COL32_WHITE, c.Dark && !active ? RESTING_PICTURE_ALPHA : 1));
    if (active)
        FillAt(draw, stripMin, stripMax, c.Accent);
    ImU32 ink = WithAlpha(active ? c.OnAccent : c.Text, alpha);
    float y = stripMin.y + app.Px(3);
    TextAt(app, app.Mono, MONO_12, ImVec2(left, y), ink, name.c_str());
    TextAt(app, app.Mono, MONO_12, ImVec2(isTwoLines ? left : right - dateWidth, isTwoLines ? y + line : y), ink, date.c_str());
    return result;
}

void PauseSlots::Save(App& app, int number)
{
    List(app);
    if (!Exists(number))
    {
        SaveNow(app, number);
        return;
    }
    QuestionSpec question;
    question.Id = "ask overwrite slot " + std::to_string(number);
    question.Title = "Save over " + Frontend::SlotName(number) + "?";
    question.Body = "The state from " + Entries[number].Slot.When + " is replaced by the game as it is now.";
    question.Yes = "Save over it";
    question.No = "Cancel";
    question.IsYesDefault = true;
    Ask(app, std::move(question), number, &PauseSlots::Save, &PauseSlots::SaveNow);
}

void PauseSlots::Ask(App& app, QuestionSpec question, int number, void (PauseSlots::*again)(App&, int), void (PauseSlots::*accept)(App&, int))
{
    question.Accept = [this, number, again, accept, stamp = Entries[number].Slot.Stamp](App& app)
    {
        List(app);
        bool isSame = Exists(number) && Entries[number].Slot.Stamp == stamp;
        (this->*(isSame ? accept : again))(app, number);
    };
    if (!Entries[number].Picture.empty())
        question.DrawPicture = [this, number](App& app, ImVec2 min, ImVec2 max) { DrawPicture(app, Entries[number], min, max, IM_COL32_WHITE); };
    app.Push(MakeQuestionScreen(std::move(question)));
}

void PauseSlots::SaveNow(App& app, int number)
{
    app.Busy = true;
    BusySlot = number;
    app.GetHost().SaveSlot(number, [ui = &app, number](bool ok)
    {
        ui->Busy = false;
        if (ok)
            ui->CloseAll();
        ui->Toast((ok ? "Saved to " : "Couldn't save to ") + Frontend::SlotName(number));
    });
}

void PauseSlots::Load(App& app, int number)
{
    if (IsHardcore(app))
    {
        app.Toast("Loading states is off in hardcore mode");
        return;
    }
    if (RefusesWithOthers(app))
        return;
    List(app);
    if (!Exists(number))
    {
        app.Toast(Frontend::SlotName(number) + " is empty now");
        return;
    }
    QuestionSpec question;
    question.Id = "ask load slot " + std::to_string(number);
    question.Title = "Load " + Frontend::SlotName(number) + "?";
    question.Body = "The game goes back to the state from " + Entries[number].Slot.When + ". Anything you haven't saved is lost.";
    question.Yes = "Load";
    question.No = "Cancel";
    question.IsYesDefault = true;
    Ask(app, std::move(question), number, &PauseSlots::Load, &PauseSlots::LoadNow);
}

void PauseSlots::LoadNow(App& app, int number)
{
    app.Busy = true;
    BusySlot = number;
    app.GetHost().LoadSlot(number, [ui = &app, number](bool ok)
    {
        ui->Busy = false;
        if (ok)
            ui->CloseAll();
        ui->Toast((ok ? "Loaded " : "Couldn't load ") + Frontend::SlotName(number));
    });
}

void PauseSlots::AskDelete(App& app, int number)
{
    List(app);
    if (!Exists(number))
    {
        app.Toast(Frontend::SlotName(number) + " is empty now");
        return;
    }
#ifdef _WIN32
    const char* bin = " goes to the recycle bin, with its screenshot (Windows asks first where there's no bin).";
#else
    const char* bin = " goes to the trash, with its screenshot (deleted for good where the desktop has no trash portal).";
#endif
    QuestionSpec question;
    question.Id = "ask delete slot " + std::to_string(number);
    question.Title = "Delete " + Frontend::SlotName(number) + "?";
    question.Body = "The state from " + Entries[number].Slot.When + bin;
    question.Yes = "Delete";
    question.No = "Cancel";
    question.IsYesDanger = true;
    Ask(app, std::move(question), number, &PauseSlots::AskDelete, &PauseSlots::DeleteNow);
}

void PauseSlots::DeleteNow(App& app, int number)
{
    bool isDeleted = app.GetHost().DeleteSlot && app.GetHost().DeleteSlot(number);
    app.Toast((isDeleted ? "Deleted " : "Couldn't delete ") + Frontend::SlotName(number));
    Refresh();
}

// ---- the States tab

bool StatesTab::DrawModes(App& app, const PauseSlots& slots, bool& isSaving, bool canLoad, bool isLoadDefault)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float x = pos.x, right = pos.x + ImGui::GetContentRegionAvail().x;
    bool wasSaving = isSaving;
    if (ModeSegment(app, "##save", "Save", wasSaving, false))
        isSaving = true;
    x += app.Px(MODE_WIDTH + MODE_GAP);
    if (canLoad)
    {
        ImGui::SetCursorScreenPos(ImVec2(x, pos.y));
        if (ModeSegment(app, "##load", "Load", !wasSaving, isLoadDefault))
            isSaving = false;
        x += app.Px(MODE_WIDTH + MODE_GAP);
    }
    x += app.Px(10);
    float textLeft = x;
    std::vector<std::string> lines = WrapLines(app, app.Mono, MONO_13, wasSaving ? "Pick a slot to save to" : "Pick a slot to load", right - x, 2);
    float line = FontPx(app, app.Mono, MONO_13), y = pos.y + (app.Px(MODE_HEIGHT) - lines.size() * line) / 2;
    for (const std::string& text : lines)
    {
        TextAt(app, app.Mono, MONO_13, ImVec2(textLeft, y), app.Terminal().Dim, text.c_str());
        x = std::max(x, textLeft + TextSize(app, app.Mono, MONO_13, text.c_str()).x);
        y += line;
    }
    // which files they are, at the end where there's room
    float room = right - x - app.Px(24);
    if (room > app.Px(120))
    {
        std::string files = Ellipsize(app, app.Mono, MONO_12, slots.FileNames(), room);
        ImVec2 size = TextSize(app, app.Mono, MONO_12, files.c_str());
        TextAt(app, app.Mono, MONO_12, ImVec2(right - size.x, pos.y + (app.Px(MODE_HEIGHT) - size.y) / 2), app.Terminal().Dim, files.c_str());
    }
    return isSaving != wasSaving;
}

bool StatesTab::Draw(App& app, PauseSlots& slots, float height, bool& isSaving)
{
    ImVec2 pos = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x / app.GetScale();
    bool isSaveMode = isSaving;
    int wanted = WantedSlot >= 0 ? WantedSlot : isSaveMode ? 0 : slots.Newest();
    bool isSwitched = DrawModes(app, slots, isSaving, !IsHardcore(app), !isSaveMode && !slots.Exists(wanted));

    int columns = SlotColumns(width), rows = (SaveSlots::kCount + columns - 1) / columns;
    float gap = app.Px(SLOT_GAP), cardWidth = (width - SLOT_GAP * (columns - 1)) / columns;
    ImVec2 size(std::floor(app.Px(cardWidth)), std::floor(app.Px(SlotGridCardHeight(cardWidth, rows, height - MODE_HEIGHT - PAUSE_GAP))));
    float top = pos.y + app.Px(MODE_HEIGHT + PAUSE_GAP);
    FocusedSlot = -1;
    for (int i = 0; i < SaveSlots::kCount; i++)
    {
        SlotCardSpec card;
        card.Number = i;
        card.Size = size;
        card.Enabled = isSaveMode || slots.Exists(i);
        card.IsDefault = i == wanted;
        card.CanHold = true;
        ImGui::SetCursorScreenPos(ImVec2(pos.x + (i % columns) * (size.x + gap), top + (i / columns) * (size.y + gap)));
        SlotCardResult result = slots.Card(app, card);
        if (result.Focused && slots.Exists(i))
            FocusedSlot = i;
        if (app.Busy)
            continue;
        if (result.LongPressed)
            slots.AskDelete(app, i);
        else if (result.Pressed && isSaveMode)
            slots.Save(app, i);
        else if (result.Pressed)
            slots.Load(app, i);
    }
    return isSwitched;
}

}
