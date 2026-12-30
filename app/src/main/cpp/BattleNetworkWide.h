#ifndef BATTLENETWORKWIDE_H
#define BATTLENETWORKWIDE_H

#include <array>
#include <vector>
#include "gamestate/GameState.h"
#include "types.h"

namespace MelonDSAndroid
{

/** What the GBA's video unit draws from, in the GBA's own layout, and its main RAM (256 KB). */
struct GbaVideoMemory
{
    const melonDS::u16* io;
    const melonDS::u16* palette;
    const melonDS::u16* vram;
    const melonDS::u16* oam;
    const melonDS::u8* ram;
};

/**
 * EXPAND for the first four Mega Man Battle Network games: one frame's scene past the 240x160 screen. The map comes from the whole one the game keeps in
 * main RAM, a battle's backdrop repeats, and sprites are the game's own.
 */
class BattleNetworkWide
{
public:
    static constexpr int SCREEN_WIDTH = 240;
    static constexpr int SCREEN_HEIGHT = 160;
    /** The most pixels of one drawRow(). */
    static constexpr int MAX_ROW_WIDTH = 1024;

    /** Whether the ROM with this CRC32 is one of the games. */
    static bool isKnown(melonDS::u32 romCrc32);

    /** [memory] of the known game [romCrc32] as it is at the end of a frame, and unchanged while this is used. */
    BattleNetworkWide(melonDS::u32 romCrc32, const GbaVideoMemory& memory);

    GameState::Scene getScene() const { return scene; }
    /** The view of [width] x [height] pixels from [left], [top] of the screen on: [frame], the game's own picture, with the scene around it. */
    void draw(const melonDS::u32* frame, melonDS::u32* pixels, int left, int top, int width, int height) const;
    /** The scene's row [y] from [firstX] to before [endX], black (with the screen's fade) if it isn't known. The layer of the text boxes and menus, BG0, is left out. */
    void drawRow(int y, int firstX, int endX, melonDS::u32* target) const;

    // The map, while the scene is Field or Text
    /** The map's size in pixels. */
    int getMapWidth() const { return mapWidth * 8; }
    int getMapHeight() const { return mapHeight * 8; }
    /** The map's pixel at the screen's top left corner. */
    int getPlaceX() const { return placeX; }
    int getPlaceY() const { return placeY; }
    /** Whether BG1 is the map's floor, not a backdrop that repeats behind it. */
    bool isFloorShown() const { return layers[1].source == Source::Map; }
    /** Where the map is in main RAM, and its bytes there with the header. */
    melonDS::u32 getMapAddress() const { return game.mapAddress; }
    melonDS::u32 getMapSize() const { return getEntriesOffset() + game.lastMapLayer * getLayerSize(); }
    /** The whole map without backdrop and sprites, getMapWidth() by getMapHeight() pixels. */
    void drawMap(melonDS::u32* pixels) const;

private:
    static constexpr int LAYERS = 4;

    struct Game
    {
        melonDS::u32 romCrc32;
        // Where the map is in main RAM
        melonDS::u32 mapAddress;
        // The map is BG1 up to this BG; a BG after it has its own scroll and repeats
        int lastMapLayer;
    };
    static const Game GAMES[];
    enum class Source { None, Map, Repeat };
    struct Layer
    {
        Source source = Source::None;
        // Map: its entries; Repeat: the 32x32 tiles in VRAM
        const melonDS::u16* entries = nullptr;
        const melonDS::u8* tiles = nullptr;
        bool is256Color = false;
        int priority = 0;
        // Where the screen's first pixel is
        int x = 0;
        int y = 0;
    };
    struct Sprite
    {
        int x, y, width, height;
        melonDS::u16 attributes[3];
    };
    struct SpritePixel
    {
        // 0 for none, as a sprite's color 0 is transparent
        melonDS::u16 color;
        melonDS::u8 priority;
        bool isBlended;
    };

    static const Game* findGame(melonDS::u32 romCrc32);
    bool isLayerOn(int layer) const { return readIo(0) >> 8 >> layer & 1; }
    bool isUsualSetup() const;
    melonDS::u32 getEntriesOffset() const { return 4 + game.lastMapLayer * 4; }
    melonDS::u32 getLayerSize() const { return mapWidth * mapHeight * 2; }
    bool readMap();
    bool haveSameScroll(int layer, int otherLayer) const;
    // Sets placeX and placeY to where the screen is on the map, by its layers from [first] on; false if it is nowhere
    bool findPlace(int first);
    // The tiles on the screen that aren't the map's in its layers [first] to [last], if they are scrolled so and the screen's first pixel is at [x], [y] of the map; stops at [limit]
    int countMisses(int first, int last, int scrollX, int scrollY, int x, int y, int limit) const;
    // Whether BG2 is a battle's panels and nothing else
    bool arePanelsShown() const;
    bool isTextShown() const;
    void readSprites();
    void readColors();
    void drawLayer(int index, int y, int firstX, int endX, melonDS::u32* target, melonDS::u8* targetLayers) const;
    void drawSprites(int y, int firstX, int endX, SpritePixel* target) const;

    melonDS::u16 readIo(melonDS::u32 address) const { return memory.io[address / 2]; }
    const melonDS::u16* shownEntries(int layer) const;

    const Game& game;
    GbaVideoMemory memory;
    GameState::Scene scene = GameState::Menu;
    bool isKnownScene = false;
    int mapWidth = 0;
    int mapHeight = 0;
    // Where the screen's first pixel is on the map
    int placeX = 0;
    int placeY = 0;
    // BG1 to the last map layer; BG0 has none
    std::array<const melonDS::u16*, LAYERS> mapEntries = {};
    std::array<Layer, LAYERS> layers;
    std::vector<Sprite> sprites;
    // The palette in mGBA's pixel format, and with the brightness effect
    std::array<melonDS::u32, 512> colors;
    std::array<melonDS::u32, 512> fadedColors;
    // The sides of a screen that isn't known: black
    melonDS::u32 unknownColor = 0;
};

}

#endif //BATTLENETWORKWIDE_H
