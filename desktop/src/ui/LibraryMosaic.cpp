// The library's Mosaic view: the packing of its tiles, and each tile with its focus moves.
#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "Icons.h"
#include "LibraryCards.h"
#include "LibraryScreen.h"
#include "MosaicLayout.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

bool KeyPressed(ImGuiKey a, ImGuiKey b, ImGuiKey c)
{
    return ImGui::IsKeyPressed(a, true) || ImGui::IsKeyPressed(b, true) || ImGui::IsKeyPressed(c, true);
}
bool UpPressed() { return KeyPressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow, ImGuiKey_GamepadLStickUp); }
bool DownPressed() { return KeyPressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow, ImGuiKey_GamepadLStickDown); }
bool LeftPressed() { return KeyPressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadLStickLeft); }
bool RightPressed() { return KeyPressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow, ImGuiKey_GamepadLStickRight); }

// white on downloaded art, under the scrim
constexpr ImU32 kOnArt = IM_COL32(255, 255, 255, 255), kOnArtSub = IM_COL32(255, 255, 255, 205);
// a featured tile's padding, its Continue pill's height and its menu button's size, at 1x
constexpr float kFeaturedPad = 16, kPillHeight = 38, kTileMenuSize = 44;

// A tile's art, title, hover and focus ring; a featured tile adds its label and when it was played. True if it drew downloaded art.
bool DrawTileArt(App& app, const Frontend::LibraryEntry& e, MosaicSize tileSize, bool showContinue, ImVec2 t0, ImVec2 t1, bool focused,
    bool hovered, bool held)
{
    const Palette& p = app.Colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    bool featured = tileSize == MosaicSize::Featured;
    ImVec2 size(t1.x - t0.x, t1.y - t0.y);
    float radius = featured ? app.Px(20) : app.Px(14);
    // the art fills the tile, with the title on a scrim (the app's tile with art): a wide tile's title screen, else the game's art
    const Frontend::ArtRef& artFile = tileSize == MosaicSize::Wide && !e.TitleArtFile.empty() ? e.TitleArtFile : e.ArtFile;
    bool art = false;
    if (!artFile.empty())
    {
        draw->AddRectFilled(t0, t1, p.SurfaceContainerHighest, radius);
        art = ArtImage(app, draw, artFile, IsTitleArt(artFile), t0, t1, radius, true);
    }
    if (!featured)
    {
        // the icon over the title (two lines at the bottom), as the app's tile without art
        float tx = app.Px(10);
        float lineH = TextSize(app, app.Medium, 15, "Ag").y;
        std::vector<std::string> lines = WrapLines(app, app.Medium, 15, e.Name(), size.x - 2 * tx, 2);
        float textH = lines.size() * lineH;
        if (art)
            Scrim(app, draw, t0, t1, t1.y - app.Px(16) - textH, radius);
        else
            GameArtIn(app, draw, e, t0, t1, radius, ImVec2(t0.x + app.Px(8), t0.y + app.Px(8)),
                ImVec2(t1.x - app.Px(8), t1.y - app.Px(12) - textH), 0.75f);
        if (held || hovered)
            draw->AddRectFilled(t0, t1, WithAlpha(p.OnSurface, held ? 0.12f : 0.08f), radius);
        float y = t1.y - app.Px(10) - textH;
        for (const std::string& line : lines)
        {
            TextAt(app, app.Medium, 15, ImVec2(t0.x + tx, y), art ? kOnArt : p.OnSurface, line.c_str());
            y += lineH;
        }
        if (focused)
            FocusRing(app, draw, t0, t1, radius);
        return art;
    }

    // featured: from the bottom up, the pill (the first one), when it was played, the title; the icon in what's left
    float pad = app.Px(kFeaturedPad), pillH = app.Px(kPillHeight), menuD = app.Px(kTileMenuSize);
    float y = t1.y - pad - (showContinue ? pillH + app.Px(10) : 0);
    std::string played = PlayedText(e.LastPlayed);
    float playedH = TextSize(app, app.Regular, 14, "Ag").y;
    float titleW = size.x - 2 * pad - (showContinue ? 0 : menuD);
    float titleLineH = TextSize(app, app.Medium, 19, "Ag").y;
    std::vector<std::string> lines = WrapLines(app, app.Medium, 19, e.Name(), titleW, 2);
    y -= playedH;
    float playedY = y;
    y -= app.Px(4) + lines.size() * titleLineH;
    float titleY = y;
    if (art)
        Scrim(app, draw, t0, t1, titleY - app.Px(12), radius);
    else
        GameArtIn(app, draw, e, t0, t1, radius, ImVec2(t0.x + pad, t0.y + app.Px(48)), ImVec2(t1.x - pad, titleY - app.Px(8)), 0.8f);
    if (held || hovered)
        draw->AddRectFilled(t0, t1, WithAlpha(p.OnSurface, held ? 0.12f : 0.08f), radius);
    // the label in the corner
    const char* eyebrow = showContinue ? "CONTINUE" : "RECENT";
    ImVec2 es = TextSize(app, app.Medium, 12, eyebrow);
    ImVec2 e0(t0.x + app.Px(12), t0.y + app.Px(12)), e1(e0.x + es.x + app.Px(14), e0.y + es.y + app.Px(6));
    draw->AddRectFilled(e0, e1, p.SecondaryContainer, app.Px(5));
    TextAt(app, app.Medium, 12, ImVec2(e0.x + app.Px(7), e0.y + app.Px(3)), p.OnSecondaryContainer, eyebrow);
    for (const std::string& line : lines)
    {
        TextAt(app, app.Medium, 19, ImVec2(t0.x + pad, titleY), art ? kOnArt : p.OnSurface, line.c_str());
        titleY += titleLineH;
    }
    if (!played.empty())
        TextAt(app, app.Regular, 14, ImVec2(t0.x + pad, playedY), art ? kOnArtSub : p.OnSurfaceVariant, played.c_str());
    if (focused)
        FocusRing(app, draw, t0, t1, radius);
    return art;
}

}

// the mosaic packed again when the games shown or the columns changed (not while scrolling: a game played or renamed changes Visible)
void LibraryScreen::PackMosaicFor(int columns, Frontend::Library* lib)
{
    if (MosaicGen == VisibleGen && MosaicColumns == columns)
        return;
    MosaicGen = VisibleGen;
    MosaicColumns = columns;
    std::vector<MosaicEntry> entries = ChooseMosaicSizes((int)Visible.size(), [&](int i) { return Visible[i]->LastPlayed; }, [&](int i)
    {
        // a game with title-screen art, one in six of them by its ROM hash (its path without one), as the app picks them
        const LibraryEntry& e = *Visible[i];
        if (!e.HasTitleArt)
            return false;
        if (lib && lib->PretendWideOneIn > 0)
        {
            // (--pretend-wide-tiles: by the path's FNV-1a)
            uint32_t h = 2166136261u;
            for (unsigned char c : LowerAscii(e.Path))
                h = (h ^ c) * 16777619u;
            return h % (uint32_t)lib->PretendWideOneIn == 0;
        }
        return IsWideMosaicGame(e.RaHash);
    });
    // the same tiles in the same order (a sync published art that changes no tile's size): no new packing, so nothing moves
    bool same = !Bands.empty() && entries.size() == PackedSizes.size() && columns == PackedColumns
        && std::equal(entries.begin(), entries.end(), PackedSizes.begin(), [](const MosaicEntry& x, const MosaicEntry& y)
        { return x.Item == y.Item && x.Size == y.Size; });
    if (same)
        return;
    PackedSizes = entries;
    PackedColumns = columns;
    Bands = PackMosaic(entries, columns);
    RowBand.clear();
    ItemTile.assign(Visible.size(), {0, 0});
    FirstFeatured = -1;
    int featured = 0, wide = 0;
    for (int b = 0; b < (int)Bands.size(); b++)
    {
        for (int r = 0; r < Bands[b].RowCount; r++)
            RowBand.push_back(b);
        for (int t = 0; t < (int)Bands[b].Tiles.size(); t++)
        {
            const MosaicPlacement& tile = Bands[b].Tiles[t];
            ItemTile[tile.Item] = {b, t};
            if (tile.Size == MosaicSize::Featured)
            {
                featured++;
                // the first band's first featured tile has the Continue pill
                if (FirstFeatured < 0 && b == 0)
                    FirstFeatured = tile.Item;
            }
            else if (tile.Size == MosaicSize::Wide)
                wide++;
        }
    }
    MosaicRows = (int)RowBand.size();
    printf("ui: mosaic of %zu games: %d columns, %d rows in %zu bands, %d featured, %d wide\n", Visible.size(), columns, MosaicRows,
        Bands.size(), featured, wide);
    fflush(stdout);
}

bool LibraryScreen::DrawMosaic(App& app, ImVec2 pos, ImVec2 area)
{
    const Palette& p = app.Colors();
    // cells of at least 150 (seven columns at 720p), rows as tall, so a cell is about square as in the app
    float gap = app.Px(12), rowH = app.Px(150);
    int columns = MosaicColumnsFor(area.x, gap, app.Px(150));
    PackMosaicFor(columns, app.GetHost().Library);
    BeginGames(app, "##mosaic", pos, area.x, area.y);
    float width = area.x;

    // the app's section label: what the order is
    int sort = SortIndex(app);
    bool anyPlayed = std::any_of(Visible.begin(), Visible.end(), [](const LibraryEntry* e) { return e->LastPlayed > 0; });
    const char* label = sort == 0 ? "A TO Z" : sort == 1 ? "Z TO A" : !anyPlayed ? nullptr : sort == 2 ? "RECENTLY PLAYED" : "LEAST RECENTLY PLAYED";
    if (label)
    {
        ImVec2 at = ImGui::GetCursorScreenPos();
        TextAt(app, app.Medium, 13, ImVec2(at.x + app.Px(2), at.y), p.OnSurfaceVariant, label);
        ImGui::Dummy(ImVec2(1, app.Px(24)));
    }
    ImVec2 origin = ImGui::GetCursorScreenPos();
    int def = DefaultIndex(app);
    ImGuiListClipper clipper;
    clipper.Begin(MosaicRows, rowH + gap);
    if (WantFocus && def < (int)ItemTile.size())
    {
        const MosaicBand& band = Bands[ItemTile[def].first];
        clipper.IncludeItemsByIndex(band.FirstRow, band.FirstRow + band.RowCount);
    }
    std::vector<char> drawn(Bands.size(), 0);
    bool any = false;
    while (clipper.Step())
    {
        if (clipper.DisplayStart >= clipper.DisplayEnd)
            continue;
        // the bands with a row in the range, each once (a featured tile's band is two rows tall)
        int b0 = RowBand[clipper.DisplayStart], b1 = RowBand[clipper.DisplayEnd - 1];
        for (int b = b0; b <= b1; b++)
        {
            if (drawn[b])
                continue;
            drawn[b] = 1;
            const MosaicBand& band = Bands[b];
            // a column's start from the whole width each time, so rounding can't add up and every row ends at the same edge
            auto colX = [&](int c) { return origin.x + std::floor(c * (width + gap) / columns); };
            for (const MosaicPlacement& tile : band.Tiles)
            {
                int rows = RowSpan(tile.Size);
                ImVec2 t0(colX(tile.Column), origin.y + (band.FirstRow + tile.Row) * (rowH + gap));
                ImVec2 t1(colX(tile.Column + ColumnSpan(tile.Size)) - gap, t0.y + rows * rowH + (rows - 1) * gap);
                any |= DrawMosaicTile(app, *Visible[tile.Item], tile, t0, t1, tile.Item == def, !HasTileAtEnd(band, tile));
            }
        }
    }
    // out of a featured tile's pill and menu button once the focus went anywhere else
    ImGuiID f = ImGui::GetFocusID();
    if (InsideTile && !PendingFocus && f != InsideTile && f != InsidePill && f != InsideMenu)
        InsideTile = InsidePill = InsideMenu = 0;
    EndGames();
    return any;
}

// ImGui's preferred-position focus can land in the gap beside a 2-row featured tile; keep it in one row.
void LibraryScreen::KeepRowForSideMoves(ImVec2 t0, ImVec2 t1)
{
    ImGuiContext& g = *GImGui;
    ImGuiWindow* window = g.NavWindow ? g.NavWindow : ImGui::GetCurrentWindow();
    ImVec2& preferred = window->RootWindowForNav->NavPreferredScoringPosRel[g.NavLayer];
    float offset = window->DC.CursorStartPos.y;
    float rowH = (t1.y - t0.y) / 2;
    float top = t0.y + rowH / 2, bottom = t1.y - rowH / 2;
    float y = preferred.y == FLT_MAX ? FLT_MAX : preferred.y + offset;
    // (a row's middle half: ImGui scores rows by the middle of a box)
    bool inRow = y != FLT_MAX && (std::fabs(y - top) < rowH / 4 || std::fabs(y - bottom) < rowH / 4);
    if (!inRow)
        preferred.y = (y != FLT_MAX && std::fabs(y - bottom) < std::fabs(y - top) ? bottom : top) - offset;
}

// The focused tile's D-pad moves: Down into a featured tile, Right stays at a row's end, and a featured tile keeps side moves in a row.
void LibraryScreen::TileFocusMoves(bool featured, bool lastInRow, ImGuiID tileId, ImGuiID pillId, ImGuiID menuId, ImVec2 t0, ImVec2 t1)
{
    if (featured && DownPressed())
    {
        // into the tile: its pill, else its menu button
        ImGui::NavMoveRequestCancel();
        InsideTile = tileId;
        PendingFocus = pillId ? pillId : menuId;
    }
    else if (lastInRow && RightPressed())
    {
        // nothing beside it: the focus stays rather than look in other rows
        ImGui::NavMoveRequestCancel();
    }
    if (featured)
        KeepRowForSideMoves(t0, t1);
}

// A mosaic tile: icon on a tinted card with title; featured tiles add label, menu button and Continue pill.
bool LibraryScreen::DrawMosaicTile(App& app, const LibraryEntry& e, const MosaicPlacement& tile, ImVec2 t0, ImVec2 t1, bool isDefault,
    bool lastInRow)
{
    bool featured = tile.Size == MosaicSize::Featured;
    bool showContinue = featured && tile.Item == FirstFeatured;
    ImVec2 size(t1.x - t0.x, t1.y - t0.y);
    ImGui::PushID((int)(e.Id ^ (e.Id >> 32)));
    ImGui::SetCursorScreenPos(t0);
    // (the pill and the menu button over it take the mouse)
    if (featured)
        ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##rom", size, ImGuiButtonFlags_EnableNav);
    ImGuiID tileId = ImGui::GetItemID();
    app.TrackFocus(isDefault);
    ClaimFocus();
    bool focused = ImGui::IsItemFocused(), hovered = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImGuiID pillId = showContinue ? ImGui::GetID("##continue") : 0;
    ImGuiID menuId = featured ? ImGui::GetID("##tilemenu") : 0;
    TilePress(app, e);
    bool any = false;
    if (focused)
    {
        Focused(app, e);
        any = true;
        TileFocusMoves(featured, lastInRow, tileId, pillId, menuId, t0, t1);
    }

    bool art = DrawTileArt(app, e, tile.Size, showContinue, t0, t1, focused, hovered, held);
    if (!featured)
    {
        ImGui::PopID();
        return any;
    }

    bool inside = InsideTile == tileId;
    if (showContinue)
        any |= DrawContinuePill(app, e, t0, t1, inside, tileId, pillId, menuId);
    any |= DrawTileMenuButton(app, e, t1, art, inside, tileId, pillId, menuId);
    ImGui::PopID();
    return any;
}

// A featured tile's Continue pill, which starts the game at once; true if it has the focus.
bool LibraryScreen::DrawContinuePill(App& app, const LibraryEntry& e, ImVec2 t0, ImVec2 t1, bool inside, ImGuiID tileId, ImGuiID pillId,
    ImGuiID menuId)
{
    const Palette& p = app.Colors();
    Host& host = app.GetHost();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float pad = app.Px(kFeaturedPad), pillH = app.Px(kPillHeight);
    ImVec2 ts = TextSize(app, app.Medium, 15, "Continue");
    ImVec2 c0(t0.x + pad, t1.y - pad - pillH), c1(c0.x + app.Px(14 + 20 + 8 + 16) + ts.x, t1.y - pad);
    ImGui::SetCursorScreenPos(c0);
    if (!inside)
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool go = ImGui::InvisibleButton("##continue", ImVec2(c1.x - c0.x, pillH), ImGuiButtonFlags_EnableNav);
    if (!inside)
        ImGui::PopItemFlag();
    app.TrackFocus(false);
    ClaimFocus();
    bool pf = ImGui::IsItemFocused(), ph = ImGui::IsItemHovered(), pa = ImGui::IsItemActive();
    if (pf)
    {
        InsideTile = tileId;
        InsidePill = pillId;
        InsideMenu = menuId;
        Focused(app, e, Part::Continue);
        if (UpPressed())
        {
            ImGui::NavMoveRequestCancel();
            PendingFocus = tileId;
        }
        else if (RightPressed())
        {
            ImGui::NavMoveRequestCancel();
            PendingFocus = menuId;
        }
    }
    ImU32 bg = pa ? Blend(p.PrimaryContainer, p.OnPrimaryContainer, 0.12f) : ph ? Blend(p.PrimaryContainer, p.OnPrimaryContainer, 0.08f)
                                                                                 : p.PrimaryContainer;
    draw->AddRectFilled(c0, c1, bg, pillH / 2);
    IconAt(app, Icon::PlayArrow, 22, ImVec2(c0.x + app.Px(14 + 10), (c0.y + c1.y) / 2), p.OnPrimaryContainer);
    TextAt(app, app.Medium, 15, ImVec2(c0.x + app.Px(14 + 20 + 8), (c0.y + c1.y - ts.y) / 2), p.OnPrimaryContainer, "Continue");
    if (pf)
        FocusRing(app, draw, c0, c1, pillH / 2);
    if (go && host.BootRom)
    {
        Focused(app, e, Part::Continue);
        printf("ui: continue %s\n", e.Path.c_str());
        fflush(stdout);
        host.BootRom(e.Path);
    }
    return pf;
}

// A featured tile's menu button, which opens the game's settings; true if it has the focus.
bool LibraryScreen::DrawTileMenuButton(App& app, const LibraryEntry& e, ImVec2 t1, bool art, bool inside, ImGuiID tileId, ImGuiID pillId,
    ImGuiID menuId)
{
    const Palette& p = app.Colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float menuD = app.Px(kTileMenuSize);
    ImVec2 m0(t1.x - app.Px(8) - menuD, t1.y - app.Px(8) - menuD);
    ImGui::SetCursorScreenPos(m0);
    if (!inside)
        ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    bool chosen = ImGui::InvisibleButton("##tilemenu", ImVec2(menuD, menuD), ImGuiButtonFlags_EnableNav);
    if (!inside)
        ImGui::PopItemFlag();
    app.TrackFocus(false);
    ClaimFocus();
    bool mf = ImGui::IsItemFocused(), mh = ImGui::IsItemHovered();
    if (mf)
    {
        InsideTile = tileId;
        InsidePill = pillId;
        InsideMenu = menuId;
        Focused(app, e, Part::Menu);
        if (UpPressed() || (LeftPressed() && !pillId))
        {
            ImGui::NavMoveRequestCancel();
            PendingFocus = tileId;
        }
        else if (LeftPressed())
        {
            ImGui::NavMoveRequestCancel();
            PendingFocus = pillId;
        }
    }
    ImVec2 c(m0.x + menuD / 2, m0.y + menuD / 2);
    if (mf)
        draw->AddCircleFilled(c, menuD / 2, p.SecondaryContainer);
    else if (mh)
        draw->AddCircleFilled(c, menuD / 2, WithAlpha(p.OnSurface, 0.08f));
    if (mf)
        draw->AddCircle(c, menuD / 2 + app.Px(4), p.Primary, 0, std::max(2.f, IM_ROUND(app.Px(3))));
    IconAt(app, Icon::MoreVert, 24, c, mf ? p.OnSecondaryContainer : art ? kOnArt : p.OnSurfaceVariant);
    if (chosen)
        OpenSettings(app, e);
    return mf;
}

}
