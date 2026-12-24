// A game's name in big letters up the left side of the library's picture, moving down without an end (the app's MovingName.kt).
#pragma once

#include <string>
#include <vector>

#include "imgui.h"

namespace Ui
{

class App;

class SideName
{
public:
    // [name] from the bottom of [min, max] up, [moved] window points down from its start, outlined or filled
    void Draw(App& app, const std::string& name, ImVec2 min, ImVec2 max, float moved, bool isOutline, ImU32 color);
    // how far it moves before it looks the same again, known once it was drawn
    float Period() const { return Length; }

private:
    // a letter turned to the left: points from the box's left edge and the name's start
    struct Letter
    {
        std::vector<std::vector<ImVec2>> Contours;
        float Bottom = 0, Top = 0;     // how far along the name it starts and ends
        float Pen = 0, Baseline = 0;   // where a baked glyph of it goes
        float FillScale = 0;           // from the baked glyph's pixels to window points
        ImWchar Char = 0;
    };

    void Build(App& app, const std::string& name, float letters);
    void DrawOutline(ImDrawList* draw, const Letter& letter, float bottom, float left, float width, ImU32 color) const;
    void DrawFill(ImDrawList* draw, const ImFontBaked* baked, const Letter& letter, float bottom, float left, ImU32 color) const;

    std::vector<Letter> Letters;
    // Depth is how far from the box's left edge their lowest part ends
    float Length = 0, LeftShift = 0, Depth = 0, BakedSize = 0;
    // what the letters were made for
    std::string BuiltName;
    float BuiltLetters = 0, BuiltDensity = 0;
};

}
