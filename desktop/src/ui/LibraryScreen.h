// The library screen's class, private to ui/, so that its bodies can sit in more than one file.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "imgui.h"
#include "CoverBackdrop.h"
#include "Library.h"
#include "LibraryCards.h"
#include "LibraryLayout.h"
#include "Screens.h"
#include "SideName.h"
#include "Terminal.h"

namespace Ui
{

// The focused item's D-pad move to [dir], taken from ImGui's navigation: true once per press, and the caller moves the focus itself or not at all.
bool TakeMove(bool isFocused, ImGuiDir dir);

// "melonadeDS" at [pos], and at [right] the version where it fits; returns where the line ends
float AppTitleAt(App& app, ImVec2 pos, float right, float size, bool hasVersion);

// the icon of a game's settings, three sliders [size] reference pixels wide in the middle of [min, max]
void SlidersAt(App& app, ImVec2 min, ImVec2 max, float size, ImU32 color);

class LibraryScreen : public Screen
{
public:
    explicit LibraryScreen(LibraryOpen open) : OpenFirst(open) {}

    const char* Id() const override { return "library"; }
    bool Back(App& app) override;
    void Tab(App& app, int direction) override;
    void MenuButton(App& app) override;
    void Clear(App& app) override;
    bool ShowsCovered() const override { return true; }
    // for the search
    bool TakesXKey() const override { return true; }
    void DeleteKey(App& app) override;
    void Extra(App& app) override;
    void Details(App& app) override;
    void Draw(App& app) override;
    // the bottom right corner of the buttons in the last frame, where the menu hangs
    ImVec2 MenuCorner() const { return ButtonsEnd; }

private:
    using LibraryEntry = Frontend::LibraryEntry;
    using Progress = Frontend::Library::Progress;
    enum class Part { Game, Settings };

    // where a frame's parts are, in window points
    struct Place
    {
        LibrarySizes Sizes;              // in reference pixels
        bool IsLow = false, IsList = false;
        ImVec2 Min, Max;                 // the window
        float GamesRight = 0;            // the picture's, strip's and list's end
        float Margin = 0;
        float ControlsTop = 0, ControlsLeft = 0;
        float NameWidth = 0;             // the moving name's column, 0 without one
        float CoverLeft = 0;             // where the cover's room and the search field start
        float GamesBottom = 0;           // the end of the picture (the strip starts) or the list
        float StripBottom = 0;           // where the bar or the foot starts
        float PlayTop = 0;
    };

    // a game in the big picture, which stays as it was while the next one wipes over it
    struct ArtLayer
    {
        LibraryEntry Game;
        SideName Name;
        float Moved = 0;
        ImU32 TintFrom = 0, TintTo = 0;
        Motion TintFade {MotionKind::TintFade};
        Frontend::ArtRef LastCover;      // the last one whose backdrop was ready, for while this game's loads
    };

    bool IsList(App& app) const;
    void SetView(App& app, bool isList);
    int SortIndex(App& app) const;
    void SetSort(App& app, int index);
    void Rebuild(App& app);
    int ShownIndex(App& app);
    const LibraryEntry* Shown(App& app);
    std::vector<std::string> Folders(App& app) const;
    bool HasLibrary(App& app) const;

    void SettleSavedFocus(App& app, const Progress& progress);
    void FollowContent(App& app, const Progress& progress);
    void OpenFirstGame(App& app, const Progress& progress);
    void AskForCovers(App& app, const Progress& progress);
    void Focused(App& app, const LibraryEntry& e, Part part = Part::Game);
    void RefocusGame();
    void FocusControls();
    void ShowGame(const LibraryEntry& e);
    void PressGame(App& app, const LibraryEntry& e, PressKind press);
    void Play(App& app, const LibraryEntry& e);
    void OpenSettings(App& app, const LibraryEntry& e);

    void StartSearch(App& app);
    void UpdateSearch(App& app);
    void CloseSearch();

    Place MakePlace(App& app);
    void DrawControls(App& app, const Place& place);
    void DrawSearch(App& app, const Place& place);
    bool DrawControl(App& app, const Place& place, int index, int count, ImVec2 min, ImVec2 max);
    void DrawBar(App& app, const Place& place);
    void DrawProgress(App& app, const Place& place, const Progress& progress);
    std::string PositionText(App& app);
    std::string OrderText(App& app);

    // LibraryArt.cpp
    void DrawArt(App& app, const Place& place);
    void PressArt(App& app, const Place& place);
    void ShowLayer(App& app, const LibraryEntry& e);
    void MoveNames(App& app, const Place& place);
    ImU32 LayerTint(App& app, ArtLayer& layer);
    Backdrop LayerBackdrop(App& app, ArtLayer& layer, bool& isCoverReady);
    void DrawLayer(App& app, const Place& place, ArtLayer& layer);
    void DrawSideBackdrop(App& app, const Place& place);
    void DrawStrip(App& app, const Place& place);
    void ScrollStrip(App& app, const StripPlaces& strip, ImVec2 min, ImVec2 max);
    void DrawChip(App& app, const Place& place, const StripPlaces& strip, int index, ImVec2 min, ImVec2 max);

    // LibraryList.cpp
    void DrawList(App& app, const Place& place);
    void DrawRow(App& app, int index, int shown);

    // LibrarySide.cpp
    void DrawSide(App& app, const Place& place);
    void DrawFoot(App& app, const Place& place);
    float DrawTitle(App& app, const std::string& title, const std::vector<TitleSize>& sizes, ImVec2 pos, float width);
    bool DetailsLink(App& app, ImVec2 min, ImVec2 max);
    void DrawPlay(App& app, ImVec2 min, float width, float height);
    bool SettingsLink(App& app, ImVec2 min, ImVec2 max);

    // LibraryPanels.cpp
    void OpenMenu(App& app);
    void OpenSort();
    void CloseSort();
    void DrawSortPage(App& app);
    void DrawSortRows(App& app);
    void DrawFilterRows(App& app);
    void DrawEmpty(App& app, const Place& place, const Progress& progress);
    void AddFolder(App& app);

    LibraryOpen OpenFirst = LibraryOpen::None;
    bool IsSortOpen = false;
    ImVec2 ButtonsEnd;
    CrestCache Crests;

    std::string Query;
    bool IsSearching = false, IsTyping = false, WantsSearch = false;
    // Filter: 0 all, 1 played, 2 not played
    int Filter = 0;
    int Shape = -1;

    // the game shown large, by its row's id; it stays when a search or filter hides it
    int64_t ShownId = 0;
    int64_t LoggedRom = 0;
    Part LoggedPart = Part::Game;
    bool IsGameFocused = false;
    // the default focus is a control instead of the shown game, and which one had it last
    bool WantsControl = false;
    int LastControl = 0;
    bool WantsFirst = false;
    double StartedAt = -1e9;
    // the pointer went too far over the picture for a press
    bool IsSwiping = false;
    // desktop_library_focus: the path of the game focused last
    std::string SavedFocus;
    bool SavedFocusRead = false, SavedFocusSettled = false;

    std::unique_ptr<ArtLayer> Top, Under;
    Motion Wipe {MotionKind::Wipe};
    uint64_t LayerGen = 0;
    double NamesMovedAt = 0;
    // the strip's place, and where it goes for StripShown at StripIndex
    float StripScroll = 0, StripTarget = 0, StripWidth = 0, StripChip = 0;
    int64_t StripShown = 0;
    int StripIndex = -1;
    double StripMovedAt = 0;

    std::string TitleText;
    std::vector<BigLine> TitleLines;
    std::vector<TitleSize> TitleSizes;
    float TitleWidth = 0, TitleScale = 0;

    std::shared_ptr<const std::vector<LibraryEntry>> Source;
    int BuiltSort = -1, BuiltFilter = -1;
    std::string BuiltQuery;
    std::vector<const LibraryEntry*> Visible;
    std::unordered_map<int64_t, int> Places; // the games' places in Visible
    uint64_t VisibleGen = 0, FallbackGen = 0;
    int Fallback = 0;
};

}
