// The mirrored pattern that stands for a game, the same as the app's for the same game (CrestPattern.kt); no ImGui, so the tests build it
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Frontend
{
struct LibraryEntry;
}

namespace Ui
{

constexpr int CREST_SIZE = 14;

// the corner a cell's triangle leaves out, clockwise as drawn
enum class CrestCorner { TopLeft, TopRight, BottomRight, BottomLeft };

// one filled cell: a square, or a triangle without its [Cut] corner
struct CrestCell
{
    int Column, Row;
    std::optional<CrestCorner> Cut;
};

struct CrestPattern
{
    std::vector<CrestCell> Strong, Faint;
};

// The same [seed] (UTF-8) always gives the same pattern; keep it per game instead of making it every frame, as it allocates.
CrestPattern MakeCrest(std::string_view seed);

// What a game's crest and its fallback tint are made from: the hash of its content, else its file name, else its name.
const std::string& CrestSeed(const Frontend::LibraryEntry& entry);

// The cells' edges in a crest [side] pixels wide: whole pixels, so neighbors share an edge, and the same from both ends.
std::array<int, CREST_SIZE + 1> CrestEdges(int side);

}
