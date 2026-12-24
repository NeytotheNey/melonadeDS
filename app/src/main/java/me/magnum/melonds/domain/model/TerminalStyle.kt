package me.magnum.melonds.domain.model

/** The color of the menus' controls. */
enum class TerminalAccent {
    MELON,
    ORANGE,
    CYAN,
    PINK;

    /** The lower-case name, which installs have saved, so entries can't be renamed. */
    fun toPreferenceValue(): String = name.lowercase()

    companion object {
        /** A missing or unknown value gives [MELON]. */
        fun fromPreferenceValue(value: String?): TerminalAccent = entries.firstOrNull { it.toPreferenceValue() == value } ?: MELON
    }
}

/** How much the menus move. */
enum class TerminalEffects {
    /** Splits, shears, prints, wipes and names that move. */
    FULL,

    /** Only short wipes. */
    LOW,
    OFF;

    /** The lower-case name, which installs have saved, so entries can't be renamed. */
    fun toPreferenceValue(): String = name.lowercase()

    companion object {
        /** A missing or unknown value gives [FULL]. */
        fun fromPreferenceValue(value: String?): TerminalEffects = entries.firstOrNull { it.toPreferenceValue() == value } ?: FULL
    }
}

/** What the player chose for the look of the menus; light or dark comes from [Theme], and so does [manila], which only the light theme shows. */
data class TerminalStyle(
    val accent: TerminalAccent = TerminalAccent.MELON,
    val effects: TerminalEffects = TerminalEffects.FULL,
    val crests: Boolean = true,
    val manila: Boolean = false,
)
