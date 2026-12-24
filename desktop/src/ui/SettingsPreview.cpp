#include "SettingsPreview.h"

#include <algorithm>

#include "Crest.h"
#include "Ui.h"

namespace Ui
{

namespace
{

// stands in for the color a game gets from its icon
constexpr ImU32 PREVIEW_TINT = IM_COL32(0xFF, 0x9D, 0x2E, 0xFF);
constexpr float CARD_GAP = 10;
constexpr float TITLE_GAP = 16;
constexpr float MIN_CREST = 64;
constexpr float CARD_GAME_HEIGHT = 270;
constexpr float CARD_RESUME_HEIGHT = 72;

}

void SettingsPreview::Play(App& app)
{
    Print.Start(app);
    Wipe.Start(app);
}

float SettingsPreview::CardHeight(App& app, bool hasResume)
{
    return app.Px(CARD_GAME_HEIGHT + (hasResume ? CARD_GAP + CARD_RESUME_HEIGHT : 0));
}

void SettingsPreview::DrawColumn(App& app, ImVec2 min, ImVec2 max)
{
    constexpr float kResumeHeight = 104;
    float bottom = max.y - app.Px(kResumeHeight + CARD_GAP);
    DrawGame(app, min, ImVec2(max.x, bottom), 240, 48);
    DrawResume(app, ImVec2(min.x, bottom + app.Px(CARD_GAP)), max.x - min.x, kResumeHeight, 74);
}

void SettingsPreview::DrawCard(App& app, ImVec2 min, ImVec2 max, bool hasResume)
{
    float bottom = min.y + app.Px(CARD_GAME_HEIGHT);
    DrawGame(app, min, ImVec2(max.x, bottom), 160, 42);
    if (hasResume)
        DrawResume(app, ImVec2(min.x, bottom + app.Px(CARD_GAP)), max.x - min.x, CARD_RESUME_HEIGHT, 56);
}

void SettingsPreview::DrawGame(App& app, ImVec2 min, ImVec2 max, float artSize, float titleSize)
{
    const TerminalColors& c = app.Terminal();
    ImU32 ink = c.Dark ? PREVIEW_TINT : c.Ink;
    BoxAt(app, min, max, {c.Dark ? c.Ground : PREVIEW_TINT, ink, 2, 0, 30, 30});

    BigLine title = FitBig(app, "Your game", titleSize, max.x - min.x - app.Px(48));
    float room = max.y - min.y - app.Px(24), gap = app.Px(TITLE_GAP), middle = (min.x + max.x) / 2;
    float art = std::min({app.Px(artSize), max.x - min.x - app.Px(48), room - title.Size.y - gap});
    bool hasArt = art >= app.Px(MIN_CREST);
    float y = (min.y + max.y - title.Size.y - (hasArt ? art + gap : 0)) / 2;
    if (hasArt)
    {
        ImVec2 a0 = Snap(app, ImVec2(middle - art / 2, y)), a1(a0.x + art, a0.y + art);
        // row by row with full effects, from the left with low ones
        bool isFull = app.Style().Effects == TerminalEffects::Full;
        ImVec2 end = isFull ? ImVec2(a1.x, a0.y + art * Print.Progress(app)) : ImVec2(a0.x + art * Wipe.Progress(app), a1.y);
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(a0, end, true);
        if (app.Style().Crests)
            DrawCrest(draw, Crest, a0, a1, ink);
        else
        {
            BigLine letters = FitBig(app, "YG", artSize * 0.7f, art, art);
            BigAt(app, letters, ImVec2(middle - letters.Size.x / 2, a0.y + (art - letters.Size.y) / 2), ink);
        }
        draw->PopClipRect();
        y += art + gap;
    }
    BigAt(app, title, ImVec2(middle - title.Size.x / 2, y), ink);
}

void SettingsPreview::DrawResume(App& app, ImVec2 pos, float width, float height, float size)
{
    ImGui::SetCursorScreenPos(pos);
    // only a picture of the button
    ImGui::BeginDisabled();
    ResumeButton(app, "##preview", "Resume", width, height, size);
    ImGui::EndDisabled();
}

}
