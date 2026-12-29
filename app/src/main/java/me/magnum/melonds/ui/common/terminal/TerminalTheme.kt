package me.magnum.melonds.ui.common.terminal

import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.input.InputMode
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalInputModeManager
import me.magnum.melonds.domain.model.TerminalStyle
import me.magnum.melonds.ui.common.rememberHasShoulderButtons

private val DefaultStyle = TerminalStyle()
private val LocalTerminalStyle = staticCompositionLocalOf { DefaultStyle }
private val LocalTerminalColors = staticCompositionLocalOf { terminalColors(dark = true, DefaultStyle.accent) }
private val LocalTerminalTypography = staticCompositionLocalOf<TerminalTypography?> { null }

/** Provides the Terminal look to [content]; the caller fills its screen with the ground color. */
@Composable
fun TerminalTheme(dark: Boolean, style: TerminalStyle = DefaultStyle, content: @Composable () -> Unit) {
    val density = LocalDensity.current
    CompositionLocalProvider(
        LocalTerminalStyle provides style,
        LocalTerminalColors provides remember(dark, style.accent, style.manila) { terminalColors(dark, style.accent, style.manila) },
        LocalTerminalTypography provides remember(density) { TerminalTypography(density) },
        content = content,
    )
}

object TerminalTheme {
    val colors: TerminalColors
        @Composable @ReadOnlyComposable get() = LocalTerminalColors.current

    val style: TerminalStyle
        @Composable @ReadOnlyComposable get() = LocalTerminalStyle.current

    val typography: TerminalTypography
        @Composable get() {
            val density = LocalDensity.current
            return LocalTerminalTypography.current ?: remember(density) { TerminalTypography(density) }
        }
}

/** Whether a controller or keyboard was used last, rather than a touch. */
@Composable
@ReadOnlyComposable
fun terminalKeysInUse(): Boolean = LocalInputModeManager.current.inputMode == InputMode.Keyboard

/** Whether tabs have their L and R boxes: also after a touch while a controller has those buttons, as they work without a focus. */
@Composable
fun terminalShowsTabSteps(): Boolean {
    val hasShoulderButtons = rememberHasShoulderButtons()
    return hasShoulderButtons || terminalKeysInUse()
}
