package me.magnum.melonds.ui.theme

import android.content.res.Resources
import android.util.TypedValue
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.TerminalStyle

private val TerminalAccent.themeOverlay: Int
    get() = when (this) {
        TerminalAccent.MELON -> R.style.ThemeOverlay_MelonDS_Accent_Melon
        TerminalAccent.ORANGE -> R.style.ThemeOverlay_MelonDS_Accent_Orange
        TerminalAccent.CYAN -> R.style.ThemeOverlay_MelonDS_Accent_Cyan
        TerminalAccent.PINK -> R.style.ThemeOverlay_MelonDS_Accent_Pink
    }

/** Sets the accent and the ground, with the colors that go with it, that the XML styles read as ?attr/terminal…, also on a theme in use. */
fun Resources.Theme.applyTerminalStyle(style: TerminalStyle) {
    applyStyle(style.accent.themeOverlay, true)
    applyStyle(if (style.manila) R.style.ThemeOverlay_MelonDS_Ground_Manila else R.style.ThemeOverlay_MelonDS_Ground, true)
}

/** Gives a theme made by hand the accent and the ground of the activity theme [source]. */
fun Resources.Theme.copyTerminalStyle(source: Resources.Theme) {
    val overlay = TypedValue()
    for (attribute in intArrayOf(R.attr.terminalAccentOverlay, R.attr.terminalGroundOverlay)) {
        if (source.resolveAttribute(attribute, overlay, true)) applyStyle(overlay.resourceId, true)
    }
}
