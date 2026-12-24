// Draws a game's crest (the app's Crest.kt).
#pragma once

#include "imgui.h"
#include "CrestPattern.h"

namespace Ui
{

// Draws [crest] in [color] as the largest centered square that fits [min, max], on whole pixels; the faint cells take [secondAlpha] of it.
void DrawCrest(ImDrawList* draw, const CrestPattern& crest, ImVec2 min, ImVec2 max, ImU32 color, float secondAlpha = 0.4f);

}
