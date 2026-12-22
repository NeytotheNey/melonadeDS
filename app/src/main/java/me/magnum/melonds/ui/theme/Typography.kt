package me.magnum.melonds.ui.theme

import androidx.compose.material3.Typography
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.sp
import me.magnum.melonds.ui.common.terminal.TERMINAL_MONO_FEATURES
import me.magnum.melonds.ui.common.terminal.TERMINAL_MONO_FONT

private val DefaultTypography = Typography()
private val MonoFontFamily = FontFamily(Font(TERMINAL_MONO_FONT))

/** Material's text styles in the Terminal look's mono font, smaller where its wide letters need it. */
internal val MelonTypography = with(DefaultTypography) {
    Typography(
        displayLarge = displayLarge.mono(),
        displayMedium = displayMedium.mono(),
        displaySmall = displaySmall.mono(),
        headlineLarge = headlineLarge.mono(),
        headlineMedium = headlineMedium.mono(),
        headlineSmall = headlineSmall.mono(18.sp, 24.sp),
        titleLarge = titleLarge.mono(18.sp, 24.sp),
        titleMedium = titleMedium.mono(15.sp),
        titleSmall = titleSmall.mono(),
        bodyLarge = bodyLarge.mono(14.sp, 20.sp),
        bodyMedium = bodyMedium.mono(13.sp),
        bodySmall = bodySmall.mono(),
        labelLarge = labelLarge.mono(13.sp),
        labelMedium = labelMedium.mono(),
        labelSmall = labelSmall.mono(),
    )
}

internal val GameOverlayTypography = Typography(
    bodyLarge = DefaultTypography.bodyLarge.copy(lineHeight = 20.sp),
    labelLarge = DefaultTypography.labelLarge.copy(fontWeight = FontWeight.Bold),
)

// Only the regular weight is bundled
private fun TextStyle.mono(size: TextUnit = fontSize, line: TextUnit = lineHeight): TextStyle = copy(
    fontFamily = MonoFontFamily,
    fontWeight = FontWeight.Normal,
    fontSize = size,
    lineHeight = line,
    letterSpacing = 0.sp,
    fontFeatureSettings = TERMINAL_MONO_FEATURES,
)
