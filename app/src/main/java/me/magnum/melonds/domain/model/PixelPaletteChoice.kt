package me.magnum.melonds.domain.model

/** The colors the player picked for the pixel menus. */
enum class PixelPaletteChoice {
    CLASSIC,
    CONSOLE_WHITE,
    CONSOLE_BLACK,
    RED,
    YELLOW,
    PURPLE,
    LIGHT_BLUE,
    INDIGO,
    WALLPAPER;

    /** The lower-case name, which installs have saved, so entries can't be renamed. */
    fun toPreferenceValue(): String = name.lowercase()

    companion object {
        /** A missing or unknown value gives [CLASSIC], and so does [WALLPAPER] where it's not available. */
        fun fromPreferenceValue(value: String?, isWallpaperAvailable: Boolean): PixelPaletteChoice {
            return available(isWallpaperAvailable).firstOrNull { it.toPreferenceValue() == value } ?: CLASSIC
        }

        /** The choices this device can draw. */
        fun available(isWallpaperAvailable: Boolean): List<PixelPaletteChoice> {
            return if (isWallpaperAvailable) entries else entries - WALLPAPER
        }
    }
}
