// The library screen's class, private to ui/, so that its bodies can sit in more than one file.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"
#include "Library.h"
#include "MosaicLayout.h"
#include "Screens.h"

namespace Ui
{

// lowercased ASCII letters: the search, and the path a wide tile is picked by
std::string LowerAscii(std::string text);

class LibraryScreen : public Screen
{
public:
    explicit LibraryScreen(LibraryOpen open) : OpenFirst(open) {}

    const char* Id() const override { return "library"; }
    bool Back(App&) override;
    void Tab(App& app, int direction) override;
    void MenuButton(App&) override;
    void Clear(App& app) override;
    void Draw(App& app) override;

private:
    using LibraryEntry = Frontend::LibraryEntry;
    enum class Part { Tile, Continue, Menu };

    int View(App& app) const;
    void SetView(App& app, int view);
    int SortIndex(App& app) const;
    void SetSort(App& app, int index);
    void Rebuild(App& app);
    int DefaultIndex(App& app) const;
    void Focused(App& app, const LibraryEntry& e, Part part = Part::Tile);
    void Open(App& app, const LibraryEntry& e);
    void OpenSettings(App& app, const LibraryEntry& e);
    void TilePress(App& app, const LibraryEntry& e);
    void ClaimFocus();
    void BeginGames(App& app, const char* id, ImVec2 pos, float width, float height);
    void EndGames();
    void DrawEmpty(App& app, const Frontend::Library::Progress& progress, const std::vector<std::string>& folders, size_t total, ImVec2 pos,
        ImVec2 area);
    void AddFolder(App& app);
    void OpenMenu();
    void CloseMenu();
    void DrawMenu(App& app, float y);

    // LibraryListGrid.cpp
    bool DrawList(App& app, ImVec2 pos, ImVec2 area);
    bool DrawGrid(App& app, ImVec2 pos, ImVec2 area);

    // LibraryMosaic.cpp
    void PackMosaicFor(int columns, Frontend::Library* lib);
    bool DrawMosaic(App& app, ImVec2 pos, ImVec2 area);
    void KeepRowForSideMoves(ImVec2 t0, ImVec2 t1);
    void TileFocusMoves(bool featured, bool lastInRow, ImGuiID tileId, ImGuiID pillId, ImGuiID menuId, ImVec2 t0, ImVec2 t1);
    bool DrawMosaicTile(App& app, const LibraryEntry& e, const MosaicPlacement& tile, ImVec2 t0, ImVec2 t1, bool isDefault, bool lastInRow);
    bool DrawContinuePill(App& app, const LibraryEntry& e, ImVec2 t0, ImVec2 t1, bool inside, ImGuiID tileId, ImGuiID pillId,
        ImGuiID menuId);
    bool DrawTileMenuButton(App& app, const LibraryEntry& e, ImVec2 t1, bool art, bool inside, ImGuiID tileId, ImGuiID pillId,
        ImGuiID menuId);

    LibraryOpen OpenFirst = LibraryOpen::None;
    bool MenuOpen = false, MenuFocus = false;
    ImGuiID MenuButtonId = 0;
    std::string Query;
    int Filter = 0;
    int Shape = -1;
    int64_t FocusedRom = 0, LoggedRom = 0;
    Part LoggedPart = Part::Tile, FocusedPart = Part::Tile;
    // desktop_library_focus: the path of the game focused last
    std::string SavedFocus;
    bool SavedFocusRead = false, SavedFocusSettled = false;
    // the tile being pressed (TilePress)
    ImGuiID PressId = 0;
    double PressStart = 0;
    bool PressFired = false, PressMouse = false, PressEnter = false;
    // an item to give the focus to when it's drawn (the mosaic's way into and out of a featured tile)
    ImGuiID PendingFocus = 0;
    // the featured tile whose Continue pill and menu button the D-pad is in (they're out of the D-pad's reach otherwise), and their ids
    ImGuiID InsideTile = 0, InsidePill = 0, InsideMenu = 0;
    // the mosaic as packed for the games shown (VisibleGen) at a number of columns
    uint64_t VisibleGen = 0, MosaicGen = ~0ull;
    std::vector<MosaicEntry> PackedSizes;
    int PackedColumns = 0;
    int MosaicColumns = 0, MosaicRows = 0;
    std::vector<MosaicBand> Bands;
    std::vector<int> RowBand;                  // each row's band
    std::vector<std::pair<int, int>> ItemTile; // each game's band and tile
    int FirstFeatured = -1;                    // the game whose tile has the Continue pill

    std::shared_ptr<const std::vector<LibraryEntry>> Source;
    int BuiltSort = -1, BuiltFilter = -1;
    std::string BuiltQuery;
    std::vector<const LibraryEntry*> Visible;
};

}
