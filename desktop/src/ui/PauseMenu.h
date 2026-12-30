// The pause menu's save slots (StatesScreen.cpp), which its Game and States tabs (PauseScreen.cpp) show, and its questions (PanelScreen.cpp).
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "SaveSlots.h"
#include "Screen.h"
#include "Terminal.h"

namespace Ui
{

// A dialog with two answers; [Accept] or [Decline] runs once it's closed by its button, and Back runs neither.
struct QuestionSpec
{
    // its log name ("ui: ...")
    std::string Id;
    std::string Title, Body;
    const char* Yes;
    const char* No;
    bool IsYesDanger = false, IsYesDefault = false;
    std::function<void(App&)> Accept, Decline;
    // draws a picture into the box under the text; without it there's no box
    std::function<void(App&, ImVec2 min, ImVec2 max)> DrawPicture;
    // it opens on its own, so for its first second a press can be meant for what was there before, and it takes none
    bool IsUnasked = false;
};
std::unique_ptr<Screen> MakeQuestionScreen(QuestionSpec spec);

enum class SlotDates { Full, Brief, None };

struct SlotCardSpec
{
    int Number = 0;
    // window points
    ImVec2 Size;
    SlotDates Dates = SlotDates::Full;
    bool Enabled = true, IsDefault = false;
    // held, it reports LongPressed
    bool CanHold = false;
};
struct SlotCardResult
{
    bool Pressed = false, LongPressed = false, Focused = false;
};

class PauseSlots
{
public:
    PauseSlots();

    // Before the slots are drawn: lists them when they may have changed, or in the next frame with [mayWait], as the folder may be slow.
    void Update(App& app, bool mayWait);
    void Refresh() { IsStale = true; }
    bool IsListed() const { return Listed; }
    bool Exists(int number) const { return Entries[number].Slot.Exists; }
    // "Pokemon Platinum.ml0 – .ml8"
    const std::string& FileNames() const { return Files; }
    // the slot saved last, the quick slot when there's none
    int Newest() const;

    SlotCardResult Card(App& app, const SlotCardSpec& spec);
    // a card [width] window points wide has its name and a date in one line
    static bool DateFits(App& app, float width, SlotDates dates);
    // a card's height without its picture, in reference pixels
    static float LabelHeight(int lines);

    // Each looks at the slots again first, as a sync tool may have changed them; Save and Load close the menu, and both ask when the slot is used.
    void Save(App& app, int number);
    void Load(App& app, int number);
    void AskDelete(App& app, int number);

private:
    struct Entry
    {
        Frontend::SaveSlots::Slot Slot;
        std::string Date, BriefDate, Picture;
        // the picture file's write time, as a state is there before its new picture
        uint64_t PictureStamp = 0;
    };
    void List(App& app);
    void SaveNow(App& app, int number);
    void LoadNow(App& app, int number);
    // asks, and again when the slot has another state by the time the answer comes
    void Ask(App& app, QuestionSpec question, int number, void (PauseSlots::*again)(App&, int), void (PauseSlots::*accept)(App&, int));
    void DeleteNow(App& app, int number);
    void DrawPicture(App& app, const Entry& entry, ImVec2 min, ImVec2 max, ImU32 tint);

    std::vector<Entry> Entries;
    std::string Files;
    bool Listed = false, IsStale = true;
    uint32_t SeenChanges = 0;
    int BusySlot = -1;
    // the picture of the newest save appears row by row, once
    Motion Print {MotionKind::Print};
    bool HasPrinted = false;
};

// The States tab: Save or Load, and a card for each slot.
class StatesTab
{
public:
    // Draws at the cursor, [height] reference pixels high before it scrolls; true when the player switched [isSaving].
    bool Draw(App& app, PauseSlots& slots, float height, bool& isSaving);
    // the slot that gets the focus when the tab opens; -1 for the one its mode is about
    int WantedSlot = -1;
    // the used slot with the focus, or -1
    int UsedSlot() const { return FocusedSlot; }

private:
    bool DrawModes(App& app, const PauseSlots& slots, bool& isSaving, bool canLoad, bool isLoadDefault);
    int FocusedSlot = -1;
};

bool IsHardcore(App& app);
// true, with a toast, while others play along: the caller doesn't rewind or load a state
bool RefusesWithOthers(App& app);

}
