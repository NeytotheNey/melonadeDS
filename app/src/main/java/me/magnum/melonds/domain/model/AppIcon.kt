package me.magnum.melonds.domain.model

/** The app's icon in the launcher. */
enum class AppIcon {
    MELON,
    BLACK;

    /** The lower-case name, which installs have saved, so entries can't be renamed. */
    fun toPreferenceValue(): String = name.lowercase()

    companion object {
        /** A missing or unknown value gives [MELON]. */
        fun fromPreferenceValue(value: String?): AppIcon = entries.firstOrNull { it.toPreferenceValue() == value } ?: MELON
    }
}
