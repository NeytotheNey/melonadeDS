// The rewind window: the game's kept states in a row along the top or bottom edge, oldest first, over the game as it stood.
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "imgui_internal.h"
#include "PlatformOGL.h"
#include "RewindSettings.h"
#include "Screens.h"
#include "Settings.h"
#include "Terminal.h"
#include "Ui.h"
#include "Widgets.h"

namespace Ui
{

namespace
{

constexpr float PICTURE_WIDTH = 95, ITEM_PADDING = 8, ITEM_GAP = 8;
constexpr float ITEM_WIDTH = PICTURE_WIDTH + 2 * (ITEM_PADDING + ITEM_GAP);
constexpr float BAND_PADDING = 12;
constexpr float WHEEL_STEP = ITEM_WIDTH;

unsigned MakePicture(const std::vector<unsigned char>& bgra, int width, int height)
{
    unsigned texture = 0;
    glGenTextures(1, &texture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    // the core's order of the colors, and no alpha
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, bgra.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
    return texture;
}

class RewindScreen : public Screen
{
public:
    ~RewindScreen() override
    {
        for (unsigned texture : Textures)
        {
            if (texture)
                Owner->DropTexture(texture);
        }
    }

    const char* Id() const override { return "rewind"; }
    bool Overlay() const override { return true; }
    bool IsWaiting() const override { return !HasList; }

    void Draw(App& app) override
    {
        if (!Answer)
            Ask(app);
        if (!HasList && Answer->IsThere)
            TakeList(app);

        const TerminalColors& c = app.Terminal();
        ImVec2 win = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
        FooterHints(app, {{"A|Enter", "Rewind", HasList && !List.States.empty()}, {"B|Esc", "Back"}}, c.Ground);
        float picture = PICTURE_WIDTH * (List.Width > 0 ? (float)List.Height / List.Width : 1.5f);
        float item = Snap(app, app.Px(picture + 2 * ITEM_PADDING + 4) + FontPx(app, app.Mono, MONO_12));
        float label = FontPx(app, app.Mono, MONO_13), height = Snap(app, label + item + app.Px(3 * BAND_PADDING));
        bool isTop = app.GetHost().Settings->GetString("rewind_window_position", "bottom") == "top";
        float top = isTop ? win.y : Snap(app, win.y + size.y - FooterHeight(app) - height);
        ImVec2 min(win.x, top), max(win.x + size.x, top + height);

        // it comes in from its edge of the window
        float hidden = Snap(app, height * (1 - Wipe.Progress(app)));
        ImVec2 shownMin(min.x, min.y + (isTop ? 0 : hidden)), shownMax(max.x, max.y - (isTop ? hidden : 0));
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(shownMin, shownMax, true);
        FillAt(draw, min, max, c.Ground);
        float line = LineWidth(app), edge = isTop ? max.y - line : min.y;
        FillAt(draw, ImVec2(min.x, edge), ImVec2(max.x, edge + line), c.Line);
        LabelAt(app, MONO_13, ImVec2(min.x + app.Px(SCREEN_MARGIN), min.y + app.Px(BAND_PADDING)), c.Dim, "Rewind");
        draw->PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(min.x, min.y + label + app.Px(2 * BAND_PADDING)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::BeginChild("##states", ImVec2(size.x, item), ImGuiChildFlags_None, ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoScrollbar);
        ImGui::PushClipRect(shownMin, shownMax, true);
        if (HasList)
            DrawStates(app, ImVec2(size.x, item), picture);
        ImGui::PopClipRect();
        ImGui::EndChild();
        ImGui::PopStyleVar();

        // a click beside it goes back to the game
        ImVec2 pressed = ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left], mouse = ImGui::GetIO().MousePos;
        auto isOutside = [&](ImVec2 at) { return ImGui::IsMousePosValid(&at) && (at.y < min.y || at.y >= max.y); };
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && isOutside(pressed) && isOutside(mouse) && !app.Busy)
            app.Pop();
    }

private:
    // what ListRewind fills, which outlives a window closed before that
    struct Reply
    {
        bool IsThere = false;
        RewindList List;
    };

    void Ask(App& app)
    {
        Owner = &app;
        Answer = std::make_shared<Reply>();
        Wipe.Start(app);
        app.GetHost().ListRewind([into = std::weak_ptr<Reply>(Answer)](RewindList list)
        {
            if (std::shared_ptr<Reply> target = into.lock())
                *target = {true, std::move(list)};
        });
    }

    void TakeList(App& app)
    {
        HasList = true;
        List = std::move(Answer->List);
        Textures.resize(List.States.size());
        ScrolledTo = -1;
        // the newest state gets the focus, which nothing could take until now
        WantFocus = true;
        app.KeepMoving();
        printf("ui: rewind states %d\n", (int)List.States.size());
        fflush(stdout);
    }

    void DrawStates(App& app, ImVec2 room, float picture)
    {
        int count = (int)List.States.size();
        ImVec2 origin = ImGui::GetWindowPos();
        if (count == 0)
        {
            const std::string text = "Nothing to go back to yet";
            ImVec2 size = LabelSize(app, MONO_14, text);
            LabelAt(app, MONO_14, ImVec2(origin.x + (room.x - size.x) / 2, origin.y + (room.y - size.y) / 2), app.Terminal().Text, text);
            return;
        }
        float width = Snap(app, app.Px(ITEM_WIDTH));
        Frontend::RewindRow row = Frontend::PlaceRewindRow(count, width, room.x);
        float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0 && ImGui::IsWindowHovered())
            ImGui::SetScrollX(std::clamp(ImGui::GetScrollX() - wheel * app.Px(WHEEL_STEP), 0.f, row.Most));
        float left = Snap(app, origin.x + row.Left - ImGui::GetScrollX());
        for (int i = 0; i < count; i++)
        {
            float gap = app.Px(ITEM_GAP), x = left + i * width;
            ImGui::SetCursorScreenPos(ImVec2(x + gap, origin.y));
            ImGui::PushID(i);
            // a click leaves the focus alone, as it may start a drag, and the row would move under the pointer
            bool isPressed = ImGui::InvisibleButton("##state", ImVec2(width - 2 * gap, room.y),
                (int)ImGuiButtonFlags_EnableNav | (int)ImGuiButtonFlags_NoNavFocus);
            ImGui::PopID();
            app.TrackFocus(i == count - 1);
            bool isFocused = ImGui::IsItemFocused();
            if (isFocused && ScrolledTo != i)
            {
                ScrolledTo = i;
                ImGui::SetScrollX(Frontend::RewindScrollTo(i, width, room.x, row.Most));
            }
            if (ImGui::IsItemVisible())
                DrawState(app, i, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), picture, isFocused);
            if (isPressed && !app.Busy)
                Rewind(app, List.States[i].Frame);
        }
        // the gap after the last one, which the scrolling counts
        ImGui::SetCursorScreenPos(ImVec2(left + count * width - 1, origin.y));
        ImGui::Dummy(ImVec2(1, 1));
    }

    void DrawState(App& app, int index, ImVec2 min, ImVec2 max, float picture, bool isFocused)
    {
        const TerminalColors& c = app.Terminal();
        RewindList::State& state = List.States[index];
        if (!Textures[index])
        {
            Textures[index] = MakePicture(state.Bgra, List.Width, List.Height);
            state.Bgra = {};
        }
        bool isActive = isFocused || ImGui::IsItemActive();
        if (isActive)
            BoxAt(app, min, max, {c.Accent});
        else if (ImGui::IsItemHovered())
            BoxAt(app, min, max, {0, c.Dim});
        float padding = app.Px(ITEM_PADDING);
        ImVec2 a = Snap(app, ImVec2(min.x + padding, min.y + padding)), b = Snap(app, ImVec2(max.x - padding, min.y + padding + app.Px(picture)));
        ImGui::GetWindowDrawList()->AddImage(ImTextureRef((ImTextureID)(intptr_t)Textures[index]), a, b);
        // so a dark picture has its edge
        if (!isActive)
            BoxAt(app, a, b, {0, c.Line});
        std::string time = Frontend::RewindTimeText(List.CurrentFrame, state.Frame);
        float textWidth = TextSize(app, app.Mono, MONO_12, time.c_str()).x;
        TextAt(app, app.Mono, MONO_12, ImVec2((min.x + max.x - textWidth) / 2, b.y + app.Px(4)), isActive ? c.OnAccent : c.Text, time.c_str());
    }

    static void Rewind(App& app, int frame)
    {
        app.Busy = true;
        app.GetHost().LoadRewind(frame, [ui = &app](bool ok)
        {
            ui->Busy = false;
            if (ok)
                ui->CloseAll();
            else
                ui->Toast("Couldn't rewind");
        });
    }

    App* Owner = nullptr;
    std::shared_ptr<Reply> Answer;
    bool HasList = false;
    RewindList List;
    std::vector<unsigned> Textures;
    // the state the row last moved for, so a drag or the wheel can leave it
    int ScrolledTo = -1;
    Motion Wipe {MotionKind::Wipe};
};

}

std::unique_ptr<Screen> MakeRewindScreen()
{
    return std::make_unique<RewindScreen>();
}

}
