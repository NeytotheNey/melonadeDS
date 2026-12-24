package me.magnum.melonds.ui.common.terminal

import androidx.compose.runtime.Immutable
import androidx.compose.ui.graphics.Color
import me.magnum.melonds.domain.model.TerminalAccent

/** Every color of the Terminal look in one theme and accent; Views read it too, through [terminalColors]. */
@Immutable
data class TerminalColors(
    val dark: Boolean,
    val ground: Color,
    /** Titles and other bright text. */
    val ink: Color,
    val text: Color,
    val dim: Color,
    val line: Color,
    val cellOff: Color,
    /** Only a fill in the light theme, where it is too pale for text on the ground. */
    val accent: Color,
    val onAccent: Color,
    /** The fill of the open tab, a picked segment and ON. */
    val selected: Color,
    val onSelected: Color,
    /** The box and label of a tab or segment that isn't picked. */
    val segmentLine: Color,
    val segmentText: Color,
    val pressed: Color,
    /** The fill, left bar and texts of the row with the focus. */
    val rowFill: Color,
    val rowBar: Color,
    val rowTitle: Color,
    val rowDetail: Color,
    val resumeFill: Color,
    val resumeInk: Color,
    val resumeHatch: Color,
    /** The big title whose halves are out of line, and the fringe of its upper and lower half. */
    val shearInk: Color,
    val shearLeft: Color,
    val shearRight: Color,
    /** The box where a slot or a game has no picture. */
    val pictureEmpty: Color,
    val danger: Color,
    val dsTag: Color,
    val gbaTag: Color,
)

/** The fill color of [accent], the same in every theme. */
fun terminalAccentColor(accent: TerminalAccent): Color = when (accent) {
    TerminalAccent.MELON -> Color(0xFFC8FF2E)
    TerminalAccent.ORANGE -> Color(0xFFFFA133)
    TerminalAccent.CYAN -> Color(0xFF2EE6F0)
    TerminalAccent.PINK -> Color(0xFFFF5C86)
}

/** The colors of the dark or light theme with [accent], the light one on manila paper when it is [manila]; needs no composition. */
fun terminalColors(dark: Boolean, accent: TerminalAccent, manila: Boolean = false): TerminalColors {
    val accentColor = terminalAccentColor(accent)
    return when {
        dark -> darkColors(accentColor)
        manila -> manilaColors(accentColor)
        else -> lightColors(accentColor)
    }
}

private val ShearCyan = Color(0xFF2EE6F0)
private val ShearPink = Color(0xFFFF3D6E)

private fun darkColors(accent: Color): TerminalColors {
    val ink = Color(0xFFF0F0EA)
    val dim = Color(0xFF9A9A93)
    val line = Color(0xFF2E2E2E)
    return TerminalColors(
        dark = true,
        ground = Color.Black,
        ink = ink,
        text = Color(0xFFD6D6D0),
        dim = dim,
        line = line,
        cellOff = Color(0xFF222222),
        accent = accent,
        onAccent = Color.Black,
        selected = accent,
        onSelected = Color.Black,
        segmentLine = line,
        segmentText = dim,
        pressed = line,
        rowFill = Color(0xFF121212),
        rowBar = accent,
        rowTitle = accent,
        rowDetail = dim,
        resumeFill = accent,
        resumeInk = Color.Black,
        resumeHatch = Color.Black.copy(alpha = 0.2f),
        shearInk = accent,
        shearLeft = ShearCyan,
        shearRight = ShearPink,
        pictureEmpty = Color(0xFF0C0C0C),
        danger = Color(0xFFFF3B3B),
        dsTag = Color(0xFF2EE6F0),
        gbaTag = Color(0xFFFF6B8A),
    )
}

private fun lightColors(accent: Color): TerminalColors {
    val ground = Color(0xFFF6F6F1)
    val ink = Color(0xFF0A0A0A)
    return TerminalColors(
        dark = false,
        ground = ground,
        ink = ink,
        text = ink,
        dim = Color(0xFF55554F),
        line = Color(0xFFBDBDB5),
        cellOff = Color(0xFFD4D4CC),
        accent = accent,
        onAccent = ink,
        selected = ink,
        onSelected = ground,
        segmentLine = ink,
        segmentText = ink,
        pressed = ink.copy(alpha = 0.12f),
        rowFill = accent,
        rowBar = ink,
        rowTitle = ink,
        rowDetail = ink,
        resumeFill = ink,
        resumeInk = accent,
        resumeHatch = accent.copy(alpha = 0.3f),
        shearInk = ink,
        shearLeft = ShearCyan,
        shearRight = ShearPink,
        pictureEmpty = Color(0xFFE4E4DC),
        danger = Color(0xFFD3202F),
        dsTag = Color(0xFF00707A),
        gbaTag = Color(0xFFB3123F),
    )
}

/** The light colors on manila paper: warm lines and empty cells, and darker red and teal, as the paper is darker than the light ground. */
private fun manilaColors(accent: Color): TerminalColors {
    val ground = Color(0xFFF1DFAE)
    return lightColors(accent).copy(
        ground = ground,
        line = Color(0xFFB8A878),
        cellOff = Color(0xFFD0BF8E),
        onSelected = ground,
        pictureEmpty = Color(0xFFE2D09C),
        danger = Color(0xFFB81926),
        dsTag = Color(0xFF00666F),
    )
}
