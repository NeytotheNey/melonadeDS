package me.magnum.melonds.ui.theme

import android.content.res.Resources
import android.util.TypedValue
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.TerminalAccent

private val TerminalAccent.themeOverlay: Int
    get() = when (this) {
        TerminalAccent.MELON -> R.style.ThemeOverlay_MelonDS_Accent_Melon
        TerminalAccent.ORANGE -> R.style.ThemeOverlay_MelonDS_Accent_Orange
        TerminalAccent.CYAN -> R.style.ThemeOverlay_MelonDS_Accent_Cyan
        TerminalAccent.PINK -> R.style.ThemeOverlay_MelonDS_Accent_Pink
    }

/** Sets the accent that the XML styles read as ?attr/terminalAccent, also on a theme in use. */
fun Resources.Theme.applyTerminalAccent(accent: TerminalAccent) {
    applyStyle(accent.themeOverlay, true)
}

/** Gives a theme made by hand the accent of the activity theme [source]. */
fun Resources.Theme.copyTerminalAccent(source: Resources.Theme) {
    val overlay = TypedValue()
    if (source.resolveAttribute(R.attr.terminalAccentOverlay, overlay, true)) {
        applyStyle(overlay.resourceId, true)
    }
}
