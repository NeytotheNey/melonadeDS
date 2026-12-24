// The Appearance page's preview (the app's SettingsPreview.kt): a made-up game's card and the RESUME button in the chosen look.
#pragma once

#include "CrestPattern.h"
#include "Terminal.h"

namespace Ui
{

class SettingsPreview
{
public:
    SettingsPreview() : Crest(MakeCrest("AMTE")) {}

    // shows how much [Effects] moves, once
    void Play(App& app);
    // beside the page, over the whole of [min, max]
    void DrawColumn(App& app, ImVec2 min, ImVec2 max);
    // over the page in a narrow window; [min] to [max] has CardHeight
    void DrawCard(App& app, ImVec2 min, ImVec2 max, bool hasResume);
    static float CardHeight(App& app, bool hasResume);

private:
    void DrawGame(App& app, ImVec2 min, ImVec2 max, float artSize, float titleSize);
    void DrawResume(App& app, ImVec2 pos, float width, float height, float size);

    CrestPattern Crest;
    Motion Print {MotionKind::Print};
    Motion Wipe {MotionKind::Wipe};
};

}
