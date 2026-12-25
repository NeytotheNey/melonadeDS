// The library's big picture: the shown game's cover or crest beside its moving name, over the strip of all games.
#include <algorithm>
#include <cmath>

#include "imgui_internal.h"
#include "LibraryScreen.h"
#include "PointerDrag.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float WASH = 0.45f;        // the ground over a backdrop, so that what lies on it stands out
constexpr float SIDE_GROUND = 0.7f;  // the ground of the details over the same backdrop
constexpr float NAME_SPEED = 40;
constexpr float SWIPE_DISTANCE = 48;
constexpr float PRESS_ROOM = 12;     // how far a press may move, as DragGesture's
constexpr float MAX_CHIP = 96, TALL_CHIP = 66;
constexpr float CHIP_ART_GAP = 8;
constexpr float SHOWN_GROWTH = 8;    // how much bigger the shown game's cover is, and its chip wider

// The part in [min, max] of a backdrop that fills the window [windowMin, windowMax] with its middle.
void BackdropAt(App& app, const Backdrop& backdrop, ImVec2 min, ImVec2 max, ImVec2 windowMin, ImVec2 windowMax)
{
    ImDrawList* draw = ImGui::GetWindowDrawList();
    float width = windowMax.x - windowMin.x, height = windowMax.y - windowMin.y;
    float scale = std::max(width / backdrop.Width, height / backdrop.Height);
    ImVec2 drawn(backdrop.Width * scale, backdrop.Height * scale);
    ImVec2 at(windowMin.x + (width - drawn.x) / 2, windowMin.y + (height - drawn.y) / 2);
    ImVec2 uv0((min.x - at.x) / drawn.x, (min.y - at.y) / drawn.y), uv1((max.x - at.x) / drawn.x, (max.y - at.y) / drawn.y);
    draw->AddImage(ImTextureRef((ImTextureID)(intptr_t)backdrop.Texture), min, max, uv0, uv1);
    FillAt(draw, min, max, WithAlpha(app.Terminal().Ground, WASH));
}

}

// ---- the picture

void LibraryScreen::ShowLayer(App& app, const LibraryEntry& e)
{
    if (Top && Top->Game.Id == e.Id)
    {
        if (LayerGen != VisibleGen)
            Top->Game = e;
    }
    else
    {
        auto next = std::make_unique<ArtLayer>();
        next->Game = e;
        next->TintFrom = next->TintTo = GameTintOf(app, e);
        if (Top)
            next->LastCover = Top->LastCover;
        // back at the game that is still being wiped over, its name goes on from where it is
        if (Under && Under->Game.Id == e.Id)
            next->Moved = Under->Moved;
        // a change during a wipe takes the place of the game that is coming, so none wait in line
        if (Top && !Under && IsMotionAllowed(MotionKind::Wipe, app.Style().Effects))
        {
            Under = std::move(Top);
            Wipe.Start(app);
        }
        Top = std::move(next);
    }
    LayerGen = VisibleGen;
    if (Under && Wipe.Progress(app) >= 1)
        Under.reset();
}

void LibraryScreen::MoveNames(App& app, const Place& place)
{
    // a name that isn't drawn or that something covers doesn't keep the menus drawing
    bool isStill = place.NameWidth <= 0 || app.KeyboardOpen() || app.TopId() != Id();
    double now = isStill ? 0 : LoopSeconds(app);
    float step = now > 0 && NamesMovedAt > 0 ? (float)std::clamp(now - NamesMovedAt, 0.0, 0.1) * app.Px(NAME_SPEED) : 0;
    NamesMovedAt = now;
    for (ArtLayer* layer : {Top.get(), Under.get()})
    {
        if (layer)
            layer->Moved = app.Style().Effects != TerminalEffects::Full ? 0 : layer->Moved + step;
        if (layer && layer->Name.Period() > 0)
            layer->Moved = std::fmod(layer->Moved, layer->Name.Period());
    }
}

ImU32 LibraryScreen::LayerTint(App& app, ArtLayer& layer)
{
    ImU32 tint = GameTintOf(app, layer.Game);
    if (tint != layer.TintTo)
    {
        layer.TintFrom = layer.TintTo;
        layer.TintTo = tint;
        layer.TintFade.Start(app);
    }
    return layer.TintFrom == layer.TintTo ? tint : Blend(layer.TintFrom, layer.TintTo, layer.TintFade.Progress(app));
}

Backdrop LibraryScreen::LayerBackdrop(App& app, ArtLayer& layer, bool& isCoverReady)
{
    const Frontend::ArtRef* cover = CoverOf(layer.Game);
    Backdrop own {BackdropState::Failed};
    if (cover)
        own = BackdropTexture(app, cover->Path, cover->Stamp);
    // not before its backdrop, which would pop in behind it
    isCoverReady = cover && own.State != BackdropState::Loading;
    if (own.State == BackdropState::Ready && (layer.LastCover.Path != cover->Path || layer.LastCover.Stamp != cover->Stamp))
        layer.LastCover = *cover;
    if (own.State == BackdropState::Failed)
        layer.LastCover = {};
    // the last game's stays up while this one's loads
    if (own.State == BackdropState::Loading && !layer.LastCover.empty())
        return BackdropTexture(app, layer.LastCover.Path, layer.LastCover.Stamp);
    return own;
}

void LibraryScreen::DrawLayer(App& app, const Place& place, ArtLayer& layer)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 min = place.Min, max(place.GamesRight, place.GamesBottom);
    FillAt(ImGui::GetWindowDrawList(), min, max, c.Ground);
    bool isCoverReady = false;
    Backdrop backdrop = LayerBackdrop(app, layer, isCoverReady);
    if (backdrop.State == BackdropState::Ready)
        BackdropAt(app, backdrop, min, max, min, place.Sizes.IsWide ? place.Max : max);

    ImU32 ink = c.Dark ? LayerTint(app, layer) : c.Ink;
    if (place.NameWidth > 0)
        layer.Name.Draw(app, layer.Game.Name(), min, ImVec2(min.x + place.NameWidth, max.y), layer.Moved, c.Dark, ink);

    bool isWide = place.Sizes.IsWide;
    ImVec2 areaMin(place.CoverLeft, place.ControlsTop + app.Px(LIBRARY_CONTROL + (isWide ? 12 : 26)));
    ImVec2 areaMax(max.x - place.Margin, max.y - app.Px(isWide ? 13 : 26));
    ImVec2 room(areaMax.x - areaMin.x, areaMax.y - areaMin.y);
    if (room.x <= 0 || room.y <= 0)
        return;
    int width = 0, height = 0;
    if (isCoverReady)
    {
        const Frontend::ArtRef* cover = CoverOf(layer.Game);
        app.ArtTexture(cover->Path, cover->Stamp, false, width, height);
    }
    // the largest box of the picture's shape, in the middle of a wide window's room and at the top of a tall one's
    ImVec2 size = width > 0 && height > 0 ? ImVec2((float)width, (float)height) : ImVec2(1, 1);
    float scale = std::min(room.x / size.x, room.y / size.y);
    size = ImVec2(size.x * scale, size.y * scale);
    ImVec2 at(areaMin.x + (room.x - size.x) / 2, isWide ? areaMin.y + (room.y - size.y) / 2 : areaMin.y), end(at.x + size.x, at.y + size.y);
    if (width <= 0 || !FramedCover(app, *CoverOf(layer.Game), at, end, ink, 2))
        GameEmblem(app, Crests, layer.Game, at, end, ink);
}

void LibraryScreen::DrawArt(App& app, const Place& place)
{
    ShowLayer(app, *Shown(app));
    MoveNames(app, place);
    ImVec2 min = place.Min, max(place.GamesRight, place.GamesBottom);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(min, max, true);
    if (Under)
    {
        DrawLayer(app, place, *Under);
        draw->PushClipRect(min, ImVec2(Snap(app, min.x + (max.x - min.x) * Wipe.Progress(app)), max.y), true);
    }
    DrawLayer(app, place, *Top);
    if (Under)
        draw->PopClipRect();
    draw->PopClipRect();
}

// The picture for the mouse and touch, since the game's chip has the focus: a press, a held one, and a swipe to the next game.
void LibraryScreen::PressArt(App& app, const Place& place)
{
    ImVec2 min = place.Min, max(place.GamesRight, place.GamesBottom);
    int shown = ShownIndex(app);
    ImGui::SetCursorScreenPos(min);
    // a press belongs to the game that was shown when it began
    ImGui::PushID((int)(Visible[shown]->Id ^ (Visible[shown]->Id >> 32)));
    ImGui::InvisibleButton("##picture", ImVec2(max.x - min.x, max.y - min.y), ImGuiButtonFlags_NoNavFocus);
    ImGui::PopID();
    PointerDrag drag = ItemPointerDrag();
    if (drag == PointerDrag::Lost)
    {
        IsSwiping = false;
        app.Press.Drop();
        return;
    }
    ImVec2 swiped(ImGui::GetIO().MousePos.x - ImGui::GetIO().MouseClickedPos[0].x, ImGui::GetIO().MousePos.y - ImGui::GetIO().MouseClickedPos[0].y);
    if (drag != PointerDrag::None && std::max(std::fabs(swiped.x), std::fabs(swiped.y)) >= app.Px(PRESS_ROOM))
    {
        IsSwiping = true;
        app.Press.Drop();
    }
    PressGame(app, *Visible[shown], HoldPress(app));
    if (drag != PointerDrag::LetGo)
        return;
    int next = shown + (swiped.x < 0 ? 1 : -1);
    if (IsSwiping && std::fabs(swiped.x) >= app.Px(SWIPE_DISTANCE) && next >= 0 && next < (int)Visible.size())
        ShowGame(*Visible[next]);
    IsSwiping = false;
}

void LibraryScreen::DrawSideBackdrop(App& app, const Place& place)
{
    // the game at the picture's right edge, which a wipe reaches last
    ArtLayer* layer = Under ? Under.get() : Top.get();
    if (!layer)
        return;
    bool isCoverReady = false;
    Backdrop backdrop = LayerBackdrop(app, *layer, isCoverReady);
    if (backdrop.State != BackdropState::Ready)
        return;
    ImVec2 min(place.GamesRight, place.Min.y);
    BackdropAt(app, backdrop, min, place.Max, place.Min, place.Max);
    FillAt(ImGui::GetWindowDrawList(), min, place.Max, WithAlpha(app.Terminal().Ground, SIDE_GROUND));
}

// ---- the strip

void LibraryScreen::ScrollStrip(App& app, const StripPlaces& strip, ImVec2 min, ImVec2 max)
{
    float room = max.x - min.x, most = std::max(strip.Total() - room, 0.f);
    double now = app.Now();
    float seconds = (float)std::clamp(now - StripMovedAt, 0.0, 0.05);
    StripMovedAt = now;
    // the neighbors stay in sight, so there is always one to press
    bool isNew = StripWidth != room || StripChip != strip.Chip;
    if (StripShown != Visible[strip.Selected]->Id || StripIndex != strip.Selected || isNew)
        StripTarget = ScrollToWhole(StripTarget, strip.Left(strip.Selected), strip.Width(strip.Selected), room, strip.Total(), strip.Chip);
    StripShown = Visible[strip.Selected]->Id;
    StripIndex = strip.Selected;
    StripWidth = room;
    StripChip = strip.Chip;

    const ImGuiIO& io = ImGui::GetIO();
    float wheel = io.MouseWheelH != 0 ? io.MouseWheelH : io.MouseWheel;
    if (wheel != 0 && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, max))
        StripTarget -= wheel * 2 * strip.Chip;
    StripTarget = std::clamp(StripTarget, 0.f, most);
    float dragged = app.Drag.Strip(ImGui::GetID("##scroll"), min, max, StripScroll, most);
    bool isDragged = dragged != StripScroll;
    if (isDragged)
        StripTarget = dragged;
    float distance = StripTarget - StripScroll;
    bool isMoving = !isNew && !isDragged && IsMotionAllowed(MotionKind::Wipe, app.Style().Effects) && std::fabs(distance) < room
        && std::fabs(distance) > 0.5f;
    StripScroll = isMoving ? StripScroll + distance * (1 - std::exp(-18 * seconds)) : StripTarget;
    if (isMoving)
        app.KeepMoving();
}

void LibraryScreen::DrawChip(App& app, const Place& place, const StripPlaces& strip, int index, ImVec2 min, ImVec2 max)
{
    const TerminalColors& c = app.Terminal();
    const LibraryEntry& e = *Visible[index];
    bool isShown = index == strip.Selected;
    ImGui::PushID((int)(e.Id ^ (e.Id >> 32)));
    ImGui::SetCursorScreenPos(min);
    // a click leaves the focus alone, since it may start a drag of the strip
    ImGui::InvisibleButton("##rom", ImVec2(max.x - min.x, max.y - min.y), (int)ImGuiButtonFlags_EnableNav | (int)ImGuiButtonFlags_NoNavFocus);
    ImGui::PopID();
    // (another chip's click may have changed the shown game just now)
    app.TrackFocus(index == ShownIndex(app) && !WantsControl);
    bool isFocused = ImGui::IsItemFocused(), isHovered = ImGui::IsItemHovered();
    PressKind press = HoldPress(app);
    if (isFocused)
        Focused(app, e);
    if (press == PressKind::Short && !isShown)
        ShowGame(e);
    else
        PressGame(app, e, press);
    if (TakeMove(isFocused, ImGuiDir_Up))
        FocusControls();
    (void)TakeMove(isFocused, ImGuiDir_Down);
    if (index == 0)
        (void)TakeMove(isFocused, ImGuiDir_Left);
    if (index + 1 == strip.Count)
        (void)TakeMove(isFocused, ImGuiDir_Right);
    if (!ImGui::IsRectVisible(min, max))
        return;

    // on black in the game's tint, or in black on its tint; the shown game has the two swapped
    ImU32 tint = e.GameTint ? e.GameTint : c.Dark ? c.Dim : c.Ground;
    bool isOnTint = isShown == c.Dark;
    ImU32 ink = !isOnTint ? tint : c.Dark ? c.OnAccent : c.Ink;
    // the strip's lines stay in sight, but under the focus ring
    float line = LineWidth(app);
    FillAt(ImGui::GetWindowDrawList(), ImVec2(min.x, min.y + line), ImVec2(max.x, max.y - (place.Sizes.IsWide ? 0 : line)),
        isOnTint ? tint : c.Dark ? c.Ground : c.Ink);
    float art = Snap(app, app.Px(place.Sizes.Strip - 2 * CHIP_ART_GAP + (isShown ? SHOWN_GROWTH : 0)));
    ImVec2 at = Snap(app, ImVec2((min.x + max.x - art) / 2, (min.y + max.y - art) / 2)), end(at.x + art, at.y + art);
    const Frontend::ArtRef* cover = CoverOf(e);
    if (!cover || !FramedCover(app, *cover, at, end, ink, 1))
        GameEmblem(app, Crests, e, at, end, ink);
    // black on the tint would leave too little of it to tell the shown game
    bool hasLightRing = c.Dark && isShown;
    if (isFocused || isHovered)
        BoxAt(app, min, max, {0, hasLightRing ? c.Text : ink, isFocused ? 2.f : 1.f, hasLightRing ? 0.f : 1.f});
}

void LibraryScreen::DrawStrip(App& app, const Place& place)
{
    const TerminalColors& c = app.Terminal();
    ImVec2 min(place.Min.x, place.GamesBottom), max(place.GamesRight, place.StripBottom);
    int count = (int)Visible.size(), shown = ShownIndex(app);
    StripPlaces strip = MakeStripPlaces(max.x - min.x, count, shown, place.Sizes.IsWide, app.Px(place.Sizes.Strip - CHIP_ART_GAP), app.Px(MAX_CHIP),
        app.Px(TALL_CHIP), app.Px(SHOWN_GROWTH));
    FillAt(ImGui::GetWindowDrawList(), min, max, c.Ground);

    ImGui::SetCursorScreenPos(min);
    // the strip scrolls itself, so ImGui must not find anything to scroll to
    ImGui::SetNextWindowContentSize(ImVec2(max.x - min.x, max.y - min.y));
    ImGui::BeginChild("##strip", ImVec2(max.x - min.x, max.y - min.y), ImGuiChildFlags_NavFlattened,
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    ScrollStrip(app, strip, min, max);
    ImU32 line = c.Dark ? c.Line : c.Ink;
    float width = LineWidth(app);
    FillAt(ImGui::GetWindowDrawList(), min, ImVec2(max.x, min.y + width), line);
    if (!place.Sizes.IsWide)
        FillAt(ImGui::GetWindowDrawList(), ImVec2(min.x, max.y - width), max, line);
    auto draw = [&](int i)
    {
        float left = min.x + strip.Left(i) - StripScroll;
        DrawChip(app, place, strip, i, ImVec2(Snap(app, left), min.y), ImVec2(Snap(app, left + strip.Width(i)), max.y));
    };
    int first = strip.First(StripScroll), last = first;
    while (last + 1 < count && strip.Left(last + 1) < StripScroll + max.x - min.x)
        last++;
    for (int i = first; i <= last; i++)
        draw(i);
    // the shown one and its neighbors also out of sight, for the focus
    for (int i = std::max(shown - 1, 0); i <= std::min(shown + 1, count - 1); i++)
    {
        if (i < first || i > last)
            draw(i);
    }
    ImGui::EndChild();
}

}
