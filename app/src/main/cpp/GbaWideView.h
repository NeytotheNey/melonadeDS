#ifndef GBAWIDEVIEW_H
#define GBAWIDEVIEW_H

#include <atomic>
#include <vector>
#include "gamestate/GameState.h"
#include "types.h"

struct mCore;
struct GBAVideoRenderer;

namespace MelonDSAndroid
{

struct GbaVideoMemory;

/**
 * EXPAND: a known GBA game's scene past the 240x160 screen. PokeDaisy's code draws the Pokemon games (gbawide/README.md); one core at a time uses it, as that
 * code has global state. BattleNetworkWide draws the Mega Man Battle Network games.
 */
class GbaWideView
{
public:
    // The largest view, the screen included, and what is drawn around it for a camera to move in
    static constexpr int MAX_WIDTH = 768;
    static constexpr int MAX_HEIGHT = 640;
    static constexpr int MAX_BORDER = 28;

    /** Whether EXPAND knows the game with this CRC32 of the whole ROM; any thread, no core needed. */
    static bool isKnown(melonDS::u32 romCrc32);
    /** [wideScene] (PK_WIDE_SCENE_*) as a GameState::Scene: a picture over the field (2), which that has not, holds the camera's zoom as a fade does. */
    static constexpr int toGameScene(int wideScene) { return wideScene == OVERLAY_SCENE ? (int) GameState::Fade : wideScene; }

    /** Any thread: on or off, with this many columns at each side and rows above and below, moved this many game pixels right and down, from the emulator thread's next frame. */
    void request(bool enabled, int sideMargin, int rowMargin, int offsetX, int offsetY);
    /** The GameState::Scene of the newest frame, or GameState::Unknown while off; any thread. */
    int getScene() const { return scene.load(std::memory_order_relaxed); }

    // The rest: emulator thread, or any thread while it is parked
    /** The loaded core this draws for, once; turnOff() must come before its end. */
    void attach(struct mCore* gbaCore, melonDS::u32 crc32);
    /** Applies the latest request before a frame; [frame] is the last one drawn. */
    void applyRequest(const melonDS::u32* frame);
    /** The view of the frame mGBA just drew, getWidth() by getHeight() in mGBA's pixel format and the caller's to change, or null while off. */
    melonDS::u32* draw(const melonDS::u32* frame);
    /** After a state load or rewind: the memory is another moment's, so the next view starts from it. */
    void jump(const melonDS::u32* frame);
    void reset();
    void turnOff();
    /** The attached core's memory, which stays where it is for the core's life. */
    GbaVideoMemory getVideoMemory() const;

    int getSideMargin() const { return sideMargin; }
    int getRowMargin() const { return rowMargin; }
    // How far the view's middle is right of the screen's, and below it
    int getOffsetX() const { return offsetX; }
    int getOffsetY() const { return offsetY; }
    int getWidth() const;
    int getHeight() const;

private:
    static constexpr int OVERLAY_SCENE = 2;
    // request()'s word: four 12-bit fields, the margins and the offsets plus the largest one, and the on bit
    static constexpr int ROW_MARGIN_SHIFT = 12;
    static constexpr int OFFSET_X_SHIFT = 24;
    static constexpr int OFFSET_Y_SHIFT = 36;
    static constexpr melonDS::u64 FIELD_MASK = 0xFFF;
    static constexpr melonDS::u64 ENABLED_BIT = 1ull << 63;

    void turnOn(const melonDS::u32* frame);
    melonDS::u32* drawBattleNetwork(const melonDS::u32* frame);
    struct GBAVideoRenderer& getRenderer() const;

    // The latest request in one word, so its parts always belong together; any thread writes, the emulator thread reads
    std::atomic<melonDS::u64> requested = 0;
    // The emulator thread writes, any thread reads
    std::atomic<int> scene = GameState::Unknown;

    // Emulator thread from here on
    struct mCore* core = nullptr;
    melonDS::u32 romCrc32 = 0;
    bool isOn = false;
    // BattleNetworkWide draws it, not PokeDaisy's code
    bool isBattleNetwork = false;
    // A known game, until PokeDaisy's code hits a bad memory access: then off until the core ends, so never the same fault twice
    bool isAvailable = false;
    int sideMargin = 0;
    int rowMargin = 0;
    int offsetX = 0;
    int offsetY = 0;
    // The view, sized for the largest one when it is first turned on
    std::vector<melonDS::u32> pixels;
    // The renderer's own functions, put back by turnOff(), as PokeDaisy's code hooks them and has no call to unhook
    void (*drawScanline)(struct GBAVideoRenderer*, int) = nullptr;
    void (*writeVRAM)(struct GBAVideoRenderer*, melonDS::u32) = nullptr;
    void (*writeOAM)(struct GBAVideoRenderer*, melonDS::u32) = nullptr;
    void (*writePalette)(struct GBAVideoRenderer*, melonDS::u32, melonDS::u16) = nullptr;
};

}

#endif //GBAWIDEVIEW_H
