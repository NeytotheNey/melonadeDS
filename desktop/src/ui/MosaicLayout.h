// Library mosaic packing, ported from MosaicLayout.kt: featured, wide and single tiles in a dense grid.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Ui
{

enum class MosaicSize { Single, Wide, Featured };

inline int ColumnSpan(MosaicSize s) { return s == MosaicSize::Single ? 1 : 2; }
inline int RowSpan(MosaicSize s) { return s == MosaicSize::Featured ? 2 : 1; }

struct MosaicEntry
{
    int Item;
    MosaicSize Size;
};

// where a tile goes in its band
struct MosaicPlacement
{
    int Item;
    MosaicSize Size;
    int Column, Row; // Row: inside the band
};

struct MosaicBand
{
    int FirstRow;  // the band's first row in the whole mosaic
    int RowCount;
    std::vector<MosaicPlacement> Tiles;
};

// A game with title art is wide when its RA hash's Kotlin hashCode mod 6 is 0, as on the phone.
bool IsWideMosaicGame(const std::string& identity);

// Tile sizes: the [maxFeatured] most recent first, then the rest; [lastPlayed] 0 means never.
std::vector<MosaicEntry> ChooseMosaicSizes(int count, const std::function<int64_t(int)>& lastPlayed, const std::function<bool(int)>& hasTitleArt,
    int maxFeatured = 2);

// Packs [entries] into [columns] columns, back-filling gaps; a tile shrinks to a single cell rather than leave a hole.
std::vector<MosaicBand> PackMosaic(const std::vector<MosaicEntry>& entries, int columns);

// whether anything in [band] sits beside [tile] on its right, in one of the rows it covers
bool HasTileAtEnd(const MosaicBand& band, const MosaicPlacement& tile);

// how many columns of at least [minCell] fit in [width] with [gutter] between them, at least 4 (the app's mosaicColumnsFor)
int MosaicColumnsFor(float width, float gutter, float minCell);

}
