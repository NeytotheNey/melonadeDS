#ifndef LUADRAW_H
#define LUADRAW_H

#include <cstddef>
#include <cstdint>
#include <vector>
#include "types.h"

namespace MelonDSAndroid
{

/** melon.draw's target: both screens at 2x in the frame texture's layout, premultiplied, every function clips; emulator thread only. */
class LuaOverlay
{
public:
    static constexpr int kScale = 2;
    static constexpr int kScreenWidth = 256 * kScale;
    static constexpr int kScreenHeight = 192 * kScale;
    static constexpr int kWidth = kScreenWidth;
    static constexpr int kHeight = (192 * 2 + 2) * kScale;
    static constexpr int kBottomScreenRow = (192 + 2) * kScale;
    // Lines of text are 12 rows of glyph with a row of space above and below (at text size 1)
    static constexpr int kLineHeight = 14;
    static constexpr int kMaxTextSize = 4;
    // Circles bigger than this (over a million screens across) are capped, so that their math fits in 64 bits
    static constexpr int64_t kMaxCircleRadius = 1ll << 29;
    // Overlay pixels per image pixel go from 1 (scale 0.5) to this (scale 8)
    static constexpr int kMaxImageScale = 8 * kScale;

    enum Screen
    {
        Top = 0,
        Bottom = 1,
    };

    // [x0, x1) x [y0, y1)
    struct Rect
    {
        int64_t x0;
        int64_t y0;
        int64_t x1;
        int64_t y1;

        bool isEmpty() const { return x0 >= x1 || y0 >= y1; }
    };

    struct TextSize
    {
        int64_t width;
        int64_t lineCount;
    };

    static Rect clipToScreen(const Rect& rect);
    static int64_t clippedArea(const Rect& rect) { Rect clipped = clipToScreen(rect); return clipped.isEmpty() ? 0 : (clipped.x1 - clipped.x0) * (clipped.y1 - clipped.y0); }
    /** The 4 sides of a rectangle outline, one DS pixel thick and inside [rect], without overlaps. */
    static void getOutlineSides(const Rect& rect, Rect sides[4]);
    /** Clips the line to the part that can touch the screen so its ends fit an int; false if none can. */
    static bool clipLine(int64_t& x0, int64_t& y0, int64_t& x1, int64_t& y1);
    // Pixels drawn by a clipped line
    static int64_t linePixelCount(int64_t x0, int64_t y0, int64_t x1, int64_t y1);
    /** Size of [text] in overlay pixels: the widest line and the line count. */
    static TextSize measureText(const char* text, size_t length);
    /** Returns how many spans (up to 2) of row [y] a circle covers, clipped to the screen; radius is at most kMaxCircleRadius. */
    static int getCircleRowSpans(int64_t middleX, int64_t middleY, int64_t radius, bool isFilled, int y, Rect spans[2]);
    // Pixels drawn by a circle, see getCircleRowSpans()
    static int64_t circlePixelCount(int64_t middleX, int64_t middleY, int64_t radius, bool isFilled);

    /** Erases every drawing, going only through rows that have any. */
    void clear();
    // Colors are premultiplied
    void fillRect(Screen screen, const Rect& rect, melonDS::u32 color);
    // Draws a line clipped by [clipLine], one DS pixel thick
    void drawLine(Screen screen, int x0, int y0, int x1, int y1, melonDS::u32 color);
    // (x, y) is the top left of the text's box, which [background] fills; each glyph pixel is [size] x [size] pixels.
    void drawText(Screen screen, int x, int y, const char* text, size_t length, melonDS::u32 color, melonDS::u32 background, int size);
    // See getCircleRowSpans()
    void drawCircle(Screen screen, int64_t middleX, int64_t middleY, int64_t radius, bool isFilled, melonDS::u32 color);
    /** Draws [width] x [height] image pixels scaled [scale] times (nearest) at (x, y) with [alpha] times the image's own. */
    void drawImage(Screen screen, int x, int y, const melonDS::u32* pixels, int stride, int width, int height, int scale, melonDS::u32 alpha);

    bool hasDrawings() const { return rowStart[Top] < rowEnd[Top] || rowStart[Bottom] < rowEnd[Bottom]; }
    // Rows of the whole overlay (bottom screen included) that may have drawings on [screen]: [start, end), empty if start >= end
    int getRowStart(Screen screen) const { return rowStart[screen]; }
    int getRowEnd(Screen screen) const { return rowEnd[screen]; }
    // Null until something is drawn
    const melonDS::u32* getPixels() const { return pixels.empty() ? nullptr : pixels.data(); }

private:
    melonDS::u32* screenRow(Screen screen, int y);
    void addRows(Screen screen, int y0, int y1);
    void blendPixel(Screen screen, int x, int y, melonDS::u32 color);

    std::vector<melonDS::u32> pixels;
    int rowStart[2] = { 0, 0 };
    int rowEnd[2] = { 0, 0 };
};

/** [color] (0xAARRGGBB) with premultiplied alpha. */
melonDS::u32 premultiplyColor(melonDS::u32 color);

/** Blends [screen]'s drawings over a picture of that screen, [width] x [height] 0xAARRGGBB pixels at 1x, keeping its alpha. */
void blendOverlayScreen(const LuaOverlay& overlay, LuaOverlay::Screen screen, melonDS::u32* pixels, int width, int height);

}

#endif //LUADRAW_H
