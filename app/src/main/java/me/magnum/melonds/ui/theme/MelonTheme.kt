package me.magnum.melonds.ui.theme

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.ripple.RippleAlpha
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.LocalRippleConfiguration
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RippleConfiguration
import androidx.compose.material3.Shapes
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import me.magnum.melonds.MelonDSApplication
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.terminalColors

private val Square = RoundedCornerShape(0.dp)
private val SquareShapes = Shapes(extraSmall = Square, small = Square, medium = Square, large = Square, extraLarge = Square)

// Material's focus highlight of 10% can't be seen on a black screen
@OptIn(ExperimentalMaterial3Api::class)
private val VisibleFocusRipple = RippleConfiguration(rippleAlpha = RippleAlpha(draggedAlpha = 0.16f, focusedAlpha = 0.24f, hoveredAlpha = 0.08f, pressedAlpha = 0.1f))

/** The Terminal look for whole activities, with Material in its colors for what has no components of its own. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun MelonTheme(
    isDarkTheme: Boolean = isSystemInDarkTheme(),
    content: @Composable () -> Unit
) {
    val style = currentTerminalStyle()
    val colorScheme = remember(isDarkTheme, style.accent, style.manila) { terminalColorScheme(terminalColors(isDarkTheme, style.accent, style.manila)) }

    MaterialTheme(
        colorScheme = colorScheme,
        shapes = SquareShapes,
        typography = MelonTypography,
    ) {
        CompositionLocalProvider(
            LocalContentColor provides MaterialTheme.colorScheme.onSurface,
            LocalRippleConfiguration provides VisibleFocusRipple,
        ) {
            TerminalTheme(isDarkTheme, style, content)
        }
    }
}

/** The look of what lies over a running game, like achievement popups, which stays apart from the menus' look. */
@Composable
fun GameOverlayTheme(content: @Composable () -> Unit) {
    val isDarkTheme = isSystemInDarkTheme()
    val context = LocalContext.current
    MaterialTheme(
        colorScheme = remember(context, isDarkTheme) { context.gameOverlayColorScheme(isDarkTheme) },
        shapes = Shapes(),
        typography = GameOverlayTypography,
    ) {
        CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.onSurface, content = content)
    }
}

@Composable
private fun currentTerminalStyle(): TerminalStyle {
    // Previews have no such application and show the default look
    val application = LocalContext.current.applicationContext as? MelonDSApplication ?: return TerminalStyle()
    val settingsRepository = application.settingsRepository
    val initialStyle = remember(settingsRepository) { settingsRepository.getTerminalStyle() }
    val style by remember(settingsRepository) { settingsRepository.observeTerminalStyle() }.collectAsState(initialStyle)
    return style
}
