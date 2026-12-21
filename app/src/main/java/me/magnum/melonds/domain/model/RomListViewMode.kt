package me.magnum.melonds.domain.model

/** How the ROM library is laid out on the launcher screen. */
enum class RomListViewMode {
    /** One row per ROM: banner icon, title and file name. */
    LIST,
    /** Uniform box-art cards in columns, title under each. */
    GRID,
    /** A removed view that an older install can still have stored; it opens as [GRID]. */
    MOSAIC,
}
