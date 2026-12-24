package me.magnum.melonds.domain.model

import androidx.appcompat.app.AppCompatDelegate

enum class Theme(val nightMode: Int) {
    LIGHT(AppCompatDelegate.MODE_NIGHT_NO),
    DARK(AppCompatDelegate.MODE_NIGHT_YES),

    /** The light theme on the cream yellow of a manila folder. */
    MANILA(AppCompatDelegate.MODE_NIGHT_NO),
    SYSTEM(AppCompatDelegate.MODE_NIGHT_FOLLOW_SYSTEM);
}