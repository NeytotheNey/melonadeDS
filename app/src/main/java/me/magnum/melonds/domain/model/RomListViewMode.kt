package me.magnum.melonds.domain.model

/** How the ROM library is laid out on the launcher screen. */
enum class RomListViewMode {
    /** One row per game: its picture, title and file name. */
    LIST,
    /** Square covers in columns. */
    TILES,
    /** One game's large picture over a strip of all games; its name is the stored value from when this was a grid. */
    GRID,
    /** A removed view that an older install can still have stored; it opens as [GRID]. */
    MOSAIC,
}
