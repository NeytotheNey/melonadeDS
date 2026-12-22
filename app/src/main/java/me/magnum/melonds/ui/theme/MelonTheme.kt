package me.magnum.melonds.ui.theme

import android.content.Context
import android.os.Build
import android.util.TypedValue
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.ripple.RippleAlpha
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.LocalRippleConfiguration
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RippleConfiguration
import androidx.compose.material3.Shapes
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import me.magnum.melonds.MelonDSApplication
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.TerminalAccent
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.ui.common.terminal.terminalColors

private val Square = RoundedCornerShape(0.dp)
private val SquareShapes = Shapes(extraSmall = Square, small = Square, medium = Square, large = Square, extraLarge = Square)

// Material's focus highlight of 10% can't be seen on a black screen
@OptIn(ExperimentalMaterial3Api::class)
private val VisibleFocusRipple = RippleConfiguration(rippleAlpha = RippleAlpha(draggedAlpha = 0.16f, focusedAlpha = 0.24f, hoveredAlpha = 0.08f, pressedAlpha = 0.1f))

/** Material in the Terminal look, for the screens and dialogs without components of their own; the user's dynamic colors win over its colors. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun MelonTheme(
    isDarkTheme: Boolean = isSystemInDarkTheme(),
    content: @Composable () -> Unit
) {
    val accent = currentTerminalAccent()
    val colorScheme = rememberColorScheme(isDarkTheme, accent) { terminalColorScheme(terminalColors(isDarkTheme, accent)) }

    MaterialTheme(
        colorScheme = colorScheme,
        shapes = SquareShapes,
        typography = MelonTypography,
    ) {
        CompositionLocalProvider(
            LocalContentColor provides MaterialTheme.colorScheme.onSurface,
            LocalRippleConfiguration provides VisibleFocusRipple,
            content = content,
        )
    }
}

/** The look of what lies over a running game, like achievement popups, which stays apart from the menus' look. */
@Composable
fun GameOverlayTheme(content: @Composable () -> Unit) {
    val isDarkTheme = isSystemInDarkTheme()
    val context = LocalContext.current
    MaterialTheme(
        colorScheme = rememberColorScheme(isDarkTheme) { context.gameOverlayColorScheme(isDarkTheme) },
        shapes = Shapes(),
        typography = GameOverlayTypography,
    ) {
        CompositionLocalProvider(LocalContentColor provides MaterialTheme.colorScheme.onSurface, content = content)
    }
}

/** The dynamic colors if they were applied to the activity, otherwise [appColors], made again when [key] changes. */
@Composable
private fun rememberColorScheme(isDarkTheme: Boolean, key: Any? = null, appColors: () -> ColorScheme): ColorScheme {
    val context = LocalContext.current
    // Dynamic colors only change with the configuration, like the dark mode or the wallpaper colors
    val configuration = LocalConfiguration.current
    return remember(context, configuration, isDarkTheme, key) {
        when {
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && context.isDynamicColorsApplied() -> {
                if (isDarkTheme) dynamicDarkColorScheme(context) else dynamicLightColorScheme(context)
            }
            else -> appColors()
        }
    }
}

@Composable
private fun currentTerminalAccent(): TerminalAccent {
    // Previews have no such application and show the default accent
    val application = LocalContext.current.applicationContext as? MelonDSApplication ?: return TerminalStyle().accent
    val settingsRepository = application.settingsRepository
    val initialStyle = remember(settingsRepository) { settingsRepository.getTerminalStyle() }
    val style by remember(settingsRepository) { settingsRepository.observeTerminalStyle() }.collectAsState(initialStyle)
    return style.accent
}

/** Whether dynamic colors were applied to this context's theme at activity creation, so Compose and Views match. */
private fun Context.isDynamicColorsApplied(): Boolean {
    val typedValue = TypedValue()
    return theme.resolveAttribute(R.attr.melonDynamicColorsApplied, typedValue, true) && typedValue.data != 0
}
