// The game's screens as they stood at the pause, in two inks and cut into strips that slipped out of line.
#pragma once

#include <memory>

#include "imgui.h"
#include "Host.h"

namespace Ui
{

class App;

class FrozenFrame
{
public:
    ~FrozenFrame();

    // Fills [min, max], with [slipped] from 0 to 1; flat strips until the picture is there, which the first call asks for.
    void Draw(App& app, ImVec2 min, ImVec2 max, bool isStacked, float slipped);

private:
    void Ask(App& app);
    void Upload();

    // what CaptureGame fills, which outlives a menu closed before that
    std::shared_ptr<GamePicture> Picture;
    App* Owner = nullptr;
    unsigned Texture = 0;
    // a GBA game's picture is one screen
    int Screens = 2;
    ImVec2 ScreenSize;
};

}
