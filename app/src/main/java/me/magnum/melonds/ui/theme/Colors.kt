package me.magnum.melonds.ui.theme

import android.content.Context
import android.content.res.Configuration
import androidx.annotation.ColorRes
import androidx.compose.material3.ColorScheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.ui.graphics.Color
import androidx.core.content.ContextCompat
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.terminal.TerminalColors

val gameMasteryColor: Color get() = Color(0xFFFFD700)

/** The Terminal colors as a Material scheme; res/values/styles.xml has the same roles for Views. */
internal fun terminalColorScheme(colors: TerminalColors): ColorScheme {
    // Menus and dialogs lie over a black screen in the dark theme, so they are a little lighter
    val raised = if (colors.dark) colors.rowFill else colors.ground
    val baseScheme = if (colors.dark) darkColorScheme() else lightColorScheme()
    return baseScheme.copy(
        primary = colors.selected,
        onPrimary = colors.onSelected,
        primaryContainer = colors.accent,
        onPrimaryContainer = colors.onAccent,
        inversePrimary = if (colors.dark) colors.ground else colors.accent,
        secondary = colors.selected,
        onSecondary = colors.onSelected,
        // Unlike in the XML theme, as Compose draws the empty part of sliders and progress bars in it
        secondaryContainer = colors.cellOff,
        onSecondaryContainer = colors.ink,
        tertiary = colors.selected,
        onTertiary = colors.onSelected,
        tertiaryContainer = colors.accent,
        onTertiaryContainer = colors.onAccent,
        error = colors.danger,
        onError = colors.ground,
        errorContainer = colors.danger,
        onErrorContainer = colors.ground,
        background = colors.ground,
        onBackground = colors.text,
        surface = colors.ground,
        onSurface = colors.text,
        surfaceVariant = colors.cellOff,
        onSurfaceVariant = colors.dim,
        // Raised surfaces are not tinted
        surfaceTint = colors.ground,
        inverseSurface = colors.ink,
        inverseOnSurface = colors.ground,
        outline = colors.dim,
        outlineVariant = colors.line,
        surfaceBright = raised,
        surfaceDim = colors.ground,
        surfaceContainer = raised,
        surfaceContainerHigh = raised,
        surfaceContainerHighest = raised,
        surfaceContainerLow = colors.ground,
        surfaceContainerLowest = colors.ground,
    )
}

/** The colors of the overlays over a running game, seeded from the melonDS red #F44336. */
internal fun Context.gameOverlayColorScheme(isDarkTheme: Boolean): ColorScheme {
    // The requested mode isn't always the mode of this context, like for the achievement list, which is always dark
    val nightMode = if (isDarkTheme) Configuration.UI_MODE_NIGHT_YES else Configuration.UI_MODE_NIGHT_NO
    val colorContext = if (resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == nightMode) {
        this
    } else {
        val configuration = Configuration(resources.configuration).apply {
            uiMode = (uiMode and Configuration.UI_MODE_NIGHT_MASK.inv()) or nightMode
        }
        createConfigurationContext(configuration)
    }
    fun color(@ColorRes id: Int) = Color(ContextCompat.getColor(colorContext, id))

    val primary = color(R.color.m3Primary)
    // The colors not set here (the scrim and the fixed colors) keep the M3 defaults, as with lightColorScheme() and darkColorScheme()
    val baseScheme = if (isDarkTheme) darkColorScheme() else lightColorScheme()
    return baseScheme.copy(
        primary = primary,
        onPrimary = color(R.color.m3OnPrimary),
        primaryContainer = color(R.color.m3PrimaryContainer),
        onPrimaryContainer = color(R.color.m3OnPrimaryContainer),
        inversePrimary = color(R.color.m3InversePrimary),
        secondary = color(R.color.m3Secondary),
        onSecondary = color(R.color.m3OnSecondary),
        secondaryContainer = color(R.color.m3SecondaryContainer),
        onSecondaryContainer = color(R.color.m3OnSecondaryContainer),
        tertiary = color(R.color.m3Tertiary),
        onTertiary = color(R.color.m3OnTertiary),
        tertiaryContainer = color(R.color.m3TertiaryContainer),
        onTertiaryContainer = color(R.color.m3OnTertiaryContainer),
        error = color(R.color.m3Error),
        onError = color(R.color.m3OnError),
        errorContainer = color(R.color.m3ErrorContainer),
        onErrorContainer = color(R.color.m3OnErrorContainer),
        background = color(R.color.m3Background),
        onBackground = color(R.color.m3OnBackground),
        surface = color(R.color.m3Surface),
        onSurface = color(R.color.m3OnSurface),
        surfaceVariant = color(R.color.m3SurfaceVariant),
        onSurfaceVariant = color(R.color.m3OnSurfaceVariant),
        // lightColorScheme() and darkColorScheme() use the primary color by default
        surfaceTint = primary,
        inverseSurface = color(R.color.m3InverseSurface),
        inverseOnSurface = color(R.color.m3InverseOnSurface),
        outline = color(R.color.m3Outline),
        outlineVariant = color(R.color.m3OutlineVariant),
        surfaceBright = color(R.color.m3SurfaceBright),
        surfaceDim = color(R.color.m3SurfaceDim),
        surfaceContainer = color(R.color.m3SurfaceContainer),
        surfaceContainerHigh = color(R.color.m3SurfaceContainerHigh),
        surfaceContainerHighest = color(R.color.m3SurfaceContainerHighest),
        surfaceContainerLow = color(R.color.m3SurfaceContainerLow),
        surfaceContainerLowest = color(R.color.m3SurfaceContainerLowest),
    )
}
