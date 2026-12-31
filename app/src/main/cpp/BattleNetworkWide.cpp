#include "BattleNetworkWide.h"

#include <algorithm>
#include <cstring>

namespace MelonDSAndroid
{

using melonDS::u8;
using melonDS::u16;
using melonDS::u32;

// Registers
static constexpr u32 DISPCNT = 0x00;
static constexpr u32 BG0CNT = 0x08;
static constexpr u32 BG0HOFS = 0x10;
static constexpr u32 WININ = 0x48;
static constexpr u32 WINOUT = 0x4A;
static constexpr u32 BLDCNT = 0x50;
static constexpr u32 BLDALPHA = 0x52;
static constexpr u32 BLDY = 0x54;
static constexpr u16 DISPCNT_MODE = 7;
static constexpr u16 DISPCNT_LINEAR_SPRITES = 1 << 6;
static constexpr u16 DISPCNT_FORCED_BLANK = 1 << 7;
static constexpr u16 DISPCNT_SPRITES = 1 << 12;
static constexpr u16 DISPCNT_ANY_LAYER = 0x1F00;

static constexpr u16 DISPCNT_WINDOWS = 0xE000;
// A window that leaves everything on, inside or outside of it
static constexpr u16 WINDOW_ALL_ON = 0x3F3F;

// Where the 32x32 entries of the field, the net and battles are; any priority, tiles and colors
static constexpr u16 LAYER_SETUP_MASK = 0xDF00;
static constexpr u16 LAYER_SETUP[4] = { 0x1C00, 0x1D00, 0x1E00, 0x1F00 };
static constexpr int RING_TILES = 32;

// The map in main RAM: width and height in tiles (u8 each), u16, the offsets of the layers' entries (u32 each, from here), then the entries
static constexpr u32 RAM_SIZE = 0x40000;
// The width is one byte of tiles
static constexpr int MAX_MAP_WIDTH = 0xFF * 8;

// A battle's panels on BG2's 32x32 tiles; the first game has two more rows above them
static constexpr int PANEL_COLUMNS = 30;
static constexpr int FIRST_PANEL_ROW = 9;
static constexpr int END_PANEL_ROW = 19;
static constexpr int ROWS_ABOVE_PANELS = 2;

// An eighth of a layer's tiles on the screen: a screen that isn't the map, or a map that's still being set up
static constexpr int TOO_MANY_MISSES = 30 * 20 / 8;

static constexpr u16 TILE_MASK = 0x3FF;
static constexpr u16 FLIP_X = 1 << 10;
static constexpr u16 FLIP_Y = 1 << 11;

static constexpr u32 SPRITE_TILES = 0x10000;
static constexpr int SPRITE_TILES_MASK = 0x7FFF;
static constexpr int SPRITE_COLORS = 256;
static constexpr int SPRITES = 128;
static constexpr u8 SPRITE_LAYER = 4;
static constexpr u8 BACKDROP_LAYER = 5;
static constexpr int SPRITE_WIDTHS[16] = { 8, 16, 8, 8, 16, 32, 8, 8, 32, 32, 16, 8, 64, 64, 32, 8 };
static constexpr int SPRITE_HEIGHTS[16] = { 8, 8, 16, 8, 16, 8, 32, 8, 32, 16, 32, 8, 64, 32, 64, 8 };

const BattleNetworkWide::Game BattleNetworkWide::GAMES[] = {
    { 0x1D347971, 0x11000, 3 }, // Mega Man Battle Network (USA)
    { 0x6D961F82, 0x11000, 3 }, // 2 (USA)
    { 0x23D0A981, 0x10800, 3 }, // 3 White (Europe)
    { 0x2120695C, 0x14000, 2 }, // 4 Red Sun (USA)
};

const BattleNetworkWide::Game* BattleNetworkWide::findGame(u32 romCrc32)
{
    const Game* game = std::find_if(std::begin(GAMES), std::end(GAMES), [&](const Game& game) { return game.romCrc32 == romCrc32; });
    return game == std::end(GAMES) ? nullptr : game;
}

bool BattleNetworkWide::isKnown(u32 romCrc32)
{
    return findGame(romCrc32) != nullptr;
}

BattleNetworkWide::BattleNetworkWide(u32 romCrc32, const GbaVideoMemory& memory) : game(*findGame(romCrc32)), memory(memory)
{
    // Between two rooms or screens nothing is on: the backdrop color goes on past the screen
    const bool isBlank = !(readIo(DISPCNT) & (DISPCNT_ANY_LAYER | DISPCNT_FORCED_BLANK));
    const bool isFading = isBlank || ((readIo(BLDCNT) & 0x80) != 0 && (readIo(BLDY) & 0x1F) != 0);
    isKnownScene = isBlank;
    const bool isUsual = isUsualSetup();
    if (isUsual && readMap())
    {
        const int last = game.lastMapLayer;
        const bool isOneMap = haveSameScroll(last - 1, last);
        // BG1 is the map's floor, or in the games with three layers on the net a backdrop with a scroll of its own, by chance the map's.
        // The floor is compared too: the layers over it can be empty
        bool isFloor = isOneMap && haveSameScroll(1, last) && findPlace(1) && (last == 2 || countMisses(1, 1, readIo(BG0HOFS + 4), readIo(BG0HOFS + 6), placeX, placeY, TOO_MANY_MISSES) < TOO_MANY_MISSES);
        isKnownScene = isFloor || (isOneMap && findPlace(last - 1));
        if (isKnownScene)
        {
            scene = isTextShown() ? GameState::Text : GameState::Field;
            for (int i = 1; i < LAYERS; i++)
            {
                layers[i].source = i <= last && (i > 1 || isFloor) ? Source::Map : Source::Repeat;
                layers[i].x = placeX;
                layers[i].y = placeY;
            }
        }
    }
    // The backdrop is BG1; the panels, BG2, end with the screen
    if (isUsual && !isKnownScene && arePanelsShown())
    {
        isKnownScene = true;
        scene = GameState::Battle;
        layers[1].source = Source::Repeat;
    }

    if (isFading)
        scene = GameState::Fade;
    readColors();
    if (!isKnownScene)
        return;

    for (int i = 1; i < LAYERS; i++)
    {
        u16 control = readIo(BG0CNT + i * 2);
        Layer& layer = layers[i];
        if (!isLayerOn(i))
            layer.source = Source::None;
        layer.tiles = reinterpret_cast<const u8*>(memory.vram) + (control >> 2 & 3) * 0x4000;
        layer.is256Color = (control & 0x80) != 0;
        layer.priority = control & 3;
        layer.entries = mapEntries[i];
        if (layer.source == Source::Repeat)
        {
            layer.entries = shownEntries(i);
            layer.x = readIo(BG0HOFS + i * 4);
            layer.y = readIo(BG0HOFS + i * 4 + 2);
        }
    }
    readSprites();
}

bool BattleNetworkWide::isUsualSetup() const
{
    const u16 display = readIo(DISPCNT);
    if (display & (DISPCNT_MODE | DISPCNT_FORCED_BLANK))
        return false;
    if ((display & DISPCNT_WINDOWS) && ((readIo(WININ) & WINDOW_ALL_ON) != WINDOW_ALL_ON || (readIo(WINOUT) & WINDOW_ALL_ON) != WINDOW_ALL_ON))
        return false;
    for (int i = 1; i <= game.lastMapLayer; i++)
    {
        if (!isLayerOn(i))
            return false;
    }
    for (int i = 0; i < LAYERS; i++)
    {
        if ((readIo(BG0CNT + i * 2) & LAYER_SETUP_MASK) != LAYER_SETUP[i])
            return false;
    }
    return true;
}

bool BattleNetworkWide::readMap()
{
    const u8* map = memory.ram + game.mapAddress;
    mapWidth = map[0];
    mapHeight = map[1];
    const u32 entriesOffset = getEntriesOffset();
    const u32 layerSize = getLayerSize();
    if (layerSize == 0 || game.mapAddress + getMapSize() > RAM_SIZE)
        return false;
    for (int i = 1; i <= game.lastMapLayer; i++)
    {
        u32 offset;
        std::memcpy(&offset, map + i * 4, sizeof(offset));
        if (offset != entriesOffset + (i - 1) * layerSize)
            return false;
        mapEntries[i] = reinterpret_cast<const u16*>(map + offset);
    }
    return true;
}

bool BattleNetworkWide::haveSameScroll(int layer, int otherLayer) const
{
    return readIo(BG0HOFS + layer * 4) == readIo(BG0HOFS + otherLayer * 4) && readIo(BG0HOFS + layer * 4 + 2) == readIo(BG0HOFS + otherLayer * 4 + 2);
}

bool BattleNetworkWide::findPlace(int first)
{
    // The scroll is the screen's middle from the map's middle, but only sure within the 32x32 tiles: of the places that far apart, the one that fits the screen best is right
    const int ringSize = RING_TILES * 8;
    const int last = game.lastMapLayer;
    const int scrollX = readIo(BG0HOFS + last * 4), scrollY = readIo(BG0HOFS + last * 4 + 2);
    const int firstX = ((scrollX + mapWidth * 4 - SCREEN_WIDTH / 2) & (ringSize - 1)) - ringSize;
    const int firstY = ((scrollY + mapHeight * 4 - SCREEN_HEIGHT / 2) & (ringSize - 1)) - ringSize;
    int misses = TOO_MANY_MISSES * (last - first + 1);
    bool isFound = false;
    for (int y = firstY; y < mapHeight * 8; y += ringSize)
    {
        for (int x = firstX; x < mapWidth * 8; x += ringSize)
        {
            int missesHere = countMisses(first, last, scrollX, scrollY, x, y, misses);
            if (missesHere < misses)
            {
                isFound = true;
                misses = missesHere;
                placeX = x;
                placeY = y;
            }
        }
    }
    return isFound;
}

const u16* BattleNetworkWide::shownEntries(int layer) const
{
    return memory.vram + (LAYER_SETUP[layer] >> 8) * 0x400;
}

int BattleNetworkWide::countMisses(int first, int last, int scrollX, int scrollY, int x, int y, int limit) const
{
    const int ringColumn = scrollX >> 3, ringRow = scrollY >> 3;
    const int mapColumn = x >> 3, mapRow = y >> 3;
    const int columns = ((x & 7) + SCREEN_WIDTH - 1) / 8 + 1, rows = ((y & 7) + SCREEN_HEIGHT - 1) / 8 + 1;
    int misses = 0;
    for (int row = 0; row < rows; row++)
    {
        for (int i = first; i <= last; i++)
        {
            const u16* shown = shownEntries(i);
            for (int column = 0; column < columns; column++)
            {
                const int atColumn = mapColumn + column, atRow = mapRow + row;
                // Off the map the game shows the map's first tile, an empty one
                bool isOnMap = atColumn >= 0 && atColumn < mapWidth && atRow >= 0 && atRow < mapHeight;
                u16 expected = mapEntries[i][isOnMap ? atRow * mapWidth + atColumn : 0];
                misses += shown[(ringRow + row) % RING_TILES * RING_TILES + (ringColumn + column) % RING_TILES] != expected;
            }
            if (misses >= limit)
                return misses;
        }
    }
    return misses;
}

bool BattleNetworkWide::arePanelsShown() const
{
    const u16* entries = shownEntries(2);
    const u16 empty = entries[RING_TILES * RING_TILES - 1];
    int panelTiles = 0;
    for (int i = 0; i < RING_TILES * RING_TILES; i++)
    {
        const int column = i % RING_TILES, row = i / RING_TILES;
        if (entries[i] == empty)
            continue;
        if (column >= PANEL_COLUMNS || row < FIRST_PANEL_ROW - ROWS_ABOVE_PANELS || row >= END_PANEL_ROW)
            return false;
        panelTiles += row >= FIRST_PANEL_ROW;
    }
    return panelTiles > PANEL_COLUMNS * (END_PANEL_ROW - FIRST_PANEL_ROW) / 2;
}

bool BattleNetworkWide::isTextShown() const
{
    // BG0 is all one empty tile, but for text boxes and the menu
    if (!(readIo(DISPCNT) & 0x100))
        return false;
    const u16* entries = shownEntries(0);
    for (int i = 0; i < SCREEN_HEIGHT / 8 * RING_TILES; i++)
    {
        if (i % RING_TILES < SCREEN_WIDTH / 8 && entries[i] != entries[0])
            return true;
    }
    return false;
}

void BattleNetworkWide::readSprites()
{
    if (!(readIo(DISPCNT) & DISPCNT_SPRITES))
        return;

    // A position past the screen wraps, so a sprite can be read as past either edge: it is at the nearer one
    auto place = [](int position, int size, int wrap, int screen)
    {
        bool isBefore = position >= screen && wrap - (position + size) < position - screen;
        return isBefore ? position - wrap : position;
    };
    for (int i = 0; i < SPRITES; i++)
    {
        const u16* attributes = memory.oam + i * 4;
        // Hidden, or rotated: the game has none of these in its fields and battles
        if (attributes[0] & 0x0300)
            continue;
        int size = attributes[0] >> 14 | (attributes[1] >> 14) << 2;
        Sprite sprite = { 0, 0, SPRITE_WIDTHS[size], SPRITE_HEIGHTS[size], { attributes[0], attributes[1], attributes[2] } };
        sprite.x = place(attributes[1] & 0x1FF, sprite.width, 512, SCREEN_WIDTH);
        sprite.y = place(attributes[0] & 0xFF, sprite.height, 256, SCREEN_HEIGHT);
        sprites.push_back(sprite);
    }
}

// As mGBA does it, on its 0xBBGGRR pixels
static u32 mixColors(u32 first, int firstWeight, u32 second, int secondWeight)
{
    u32 mixed = 0;
    for (int shift = 0; shift < 24; shift += 8)
    {
        u32 channel = ((first >> shift & 0xFF) * firstWeight + (second >> shift & 0xFF) * secondWeight) / 16;
        mixed |= std::min<u32>(channel, 0xFF) << shift;
    }
    return mixed;
}

void BattleNetworkWide::readColors()
{
    const int effect = readIo(BLDCNT) >> 6 & 3;
    const int brightness = std::min(readIo(BLDY) & 0x1F, 16);
    auto fade = [&](u32 color) { return effect < 2 ? color : mixColors(color, 16 - brightness, effect == 2 ? 0xFFFFFF : 0, brightness); };
    for (size_t i = 0; i < colors.size(); i++)
    {
        u32 color = memory.palette[i];
        color = (color & 0x1F) << 3 | (color >> 5 & 0x1F) << 11 | (color >> 10 & 0x1F) << 19;
        color |= color >> 5 & 0x070707;
        colors[i] = color;
        fadedColors[i] = fade(color);
    }
    // Through a white flash the sides of any screen go along
    unknownColor = readIo(BLDCNT) >> BACKDROP_LAYER & 1 ? fade(0) : 0;
}

void BattleNetworkWide::drawLayer(int index, int y, int firstX, int endX, u32* target, u8* targetLayers) const
{
    const Layer& layer = layers[index];
    const bool isMap = layer.source == Source::Map;
    const int atY = layer.y + y;
    if (layer.source == Source::None || (isMap && (atY < 0 || atY >= mapHeight * 8)))
        return;

    const int rowStart = isMap ? (atY >> 3) * mapWidth : (atY >> 3 & (RING_TILES - 1)) * RING_TILES;
    const std::array<u32, 512>& palette = readIo(BLDCNT) >> index & 1 ? fadedColors : colors;
    for (int x = firstX; x < endX; x++)
    {
        const int atX = layer.x + x;
        if (isMap && (atX < 0 || atX >= mapWidth * 8))
            continue;

        u16 entry = layer.entries[rowStart + (isMap ? atX >> 3 : atX >> 3 & (RING_TILES - 1))];
        int tileX = entry & FLIP_X ? 7 - (atX & 7) : atX & 7, tileY = entry & FLIP_Y ? 7 - (atY & 7) : atY & 7;
        int color;
        if (layer.is256Color)
        {
            // The last tiles are past the BGs' 64 KB, which show nothing
            const u8* tile = layer.tiles + (entry & TILE_MASK) * 64;
            color = tile < reinterpret_cast<const u8*>(memory.vram) + SPRITE_TILES ? tile[tileY * 8 + tileX] : 0;
        }
        else
        {
            const u8* tile = layer.tiles + (entry & TILE_MASK) * 32;
            u8 pair = tile < reinterpret_cast<const u8*>(memory.vram) + SPRITE_TILES ? tile[tileY * 4 + tileX / 2] : 0;
            color = tileX & 1 ? pair >> 4 : pair & 0xF;
            if (color)
                color |= entry >> 12 << 4;
        }
        if (color)
        {
            target[x - firstX] = palette[color];
            targetLayers[x - firstX] = (u8) index;
        }
    }
}

void BattleNetworkWide::drawSprites(int y, int firstX, int endX, SpritePixel* target) const
{
    const u8* tiles = reinterpret_cast<const u8*>(memory.vram) + SPRITE_TILES;
    const bool isLinear = (readIo(DISPCNT) & DISPCNT_LINEAR_SPRITES) != 0;
    // The first in OAM is on top among those of one priority
    for (const Sprite& sprite : sprites)
    {
        if (y < sprite.y || y >= sprite.y + sprite.height)
            continue;

        const u16 mode = sprite.attributes[0] >> 10 & 3;
        const bool is256Color = (sprite.attributes[0] & 0x2000) != 0;
        const u8 priority = sprite.attributes[2] >> 10 & 3;
        const int spriteY = sprite.attributes[1] & 0x2000 ? sprite.height - 1 - (y - sprite.y) : y - sprite.y;
        const int tileUnits = is256Color ? 2 : 1;
        const int tileRow = (sprite.attributes[2] & TILE_MASK) + spriteY / 8 * (isLinear ? sprite.width / 8 * tileUnits : 32);
        for (int x = std::max(firstX, sprite.x); x < std::min(endX, sprite.x + sprite.width); x++)
        {
            SpritePixel& pixel = target[x - firstX];
            if (pixel.color && pixel.priority <= priority)
                continue;

            const int spriteX = sprite.attributes[1] & 0x1000 ? sprite.width - 1 - (x - sprite.x) : x - sprite.x;
            const int tile = (tileRow + spriteX / 8 * tileUnits) * 32;
            int color;
            if (is256Color)
                color = tiles[(tile + (spriteY & 7) * 8 + (spriteX & 7)) & SPRITE_TILES_MASK];
            else
            {
                u8 pair = tiles[(tile + (spriteY & 7) * 4 + (spriteX & 7) / 2) & SPRITE_TILES_MASK];
                color = spriteX & 1 ? pair >> 4 : pair & 0xF;
                if (color)
                    color |= sprite.attributes[2] >> 12 << 4;
            }
            if (color)
                pixel = { (u16) (SPRITE_COLORS + color), priority, mode == 1 };
            else if (pixel.color)
            {
                // As on the GBA, a clear pixel in front gives the one behind it its priority and blending
                pixel.priority = priority;
                pixel.isBlended = mode == 1;
            }
        }
    }
}

void BattleNetworkWide::drawRow(int y, int firstX, int endX, u32* target) const
{
    const int width = endX - firstX;
    if (!isKnownScene)
    {
        std::fill_n(target, width, unknownColor);
        return;
    }

    const u16 blend = readIo(BLDCNT);
    std::array<u8, MAX_ROW_WIDTH> targetLayers;
    std::array<SpritePixel, MAX_ROW_WIDTH> spritePixels;
    std::fill_n(target, width, (blend >> BACKDROP_LAYER & 1 ? fadedColors : colors)[0]);
    std::fill_n(targetLayers.begin(), width, BACKDROP_LAYER);
    std::fill_n(spritePixels.begin(), width, SpritePixel {});
    drawSprites(y, firstX, endX, spritePixels.data());

    const int firstWeight = std::min(readIo(BLDALPHA) & 0x1F, 16), secondWeight = std::min(readIo(BLDALPHA) >> 8 & 0x1F, 16);
    for (int priority = 3; priority >= 0; priority--)
    {
        for (int i = LAYERS - 1; i > 0; i--)
        {
            if (layers[i].priority == priority)
                drawLayer(i, y, firstX, endX, target, targetLayers.data());
        }
        for (int x = 0; x < width; x++)
        {
            const SpritePixel& pixel = spritePixels[x];
            if (!pixel.color || pixel.priority != priority)
                continue;
            if (pixel.isBlended && (blend >> 8 >> targetLayers[x] & 1))
                target[x] = mixColors(colors[pixel.color], firstWeight, target[x], secondWeight);
            else
                target[x] = (blend >> SPRITE_LAYER & 1 ? fadedColors : colors)[pixel.color];
            targetLayers[x] = SPRITE_LAYER;
        }
    }
}

void BattleNetworkWide::drawMap(u32* pixels) const
{
    const int width = getMapWidth();
    std::array<u8, MAX_MAP_WIDTH> targetLayers;
    for (int row = 0; row < getMapHeight(); row++)
    {
        u32* target = pixels + (size_t) row * width;
        std::fill_n(target, width, colors[0]);
        for (int priority = 3; priority >= 0; priority--)
        {
            for (int i = LAYERS - 1; i > 0; i--)
            {
                if (layers[i].priority == priority && layers[i].source == Source::Map)
                    drawLayer(i, row - placeY, -placeX, width - placeX, target, targetLayers.data());
            }
        }
    }
}

void BattleNetworkWide::draw(const u32* frame, u32* pixels, int left, int top, int width, int height) const
{
    const int right = left + width;
    // The part of the screen in the view
    const int screenLeft = std::clamp(0, left, right), screenRight = std::clamp((int) SCREEN_WIDTH, left, right);
    for (int row = 0; row < height; row++)
    {
        const int y = top + row;
        u32* target = pixels + (size_t) row * width;
        if (y < 0 || y >= SCREEN_HEIGHT || screenLeft == screenRight)
        {
            drawRow(y, left, right, target);
            continue;
        }
        drawRow(y, left, screenLeft, target);
        std::copy_n(frame + y * SCREEN_WIDTH + screenLeft, screenRight - screenLeft, target + screenLeft - left);
        drawRow(y, screenRight, right, target + screenRight - left);
    }
}

}
