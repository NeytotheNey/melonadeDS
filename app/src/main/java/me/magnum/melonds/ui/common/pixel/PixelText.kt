package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import me.magnum.melonds.R

// The one place the pixel font is chosen
private val PixelFontFamily = FontFamily(Font(R.font.jersey10_regular))

/** The pixel UI's text styles, sized in dp rather than sp so the pixel font keeps its grid at any font scale. */
@Immutable
class PixelTypography internal constructor(density: Density) {
    val big = style(density, 32.dp, WIDE_SPACING)
    val title = style(density, 24.dp)
    val label = style(density, 20.dp)
    val body = style(density, 18.dp)
    val small = style(density, 16.dp)
    val caps = style(density, 16.dp, WIDE_SPACING)

    private companion object {
        val SPACING = 1.dp
        val WIDE_SPACING = 2.dp

        fun style(density: Density, size: Dp, spacing: Dp = SPACING): TextStyle {
            return with(density) { TextStyle(fontFamily = PixelFontFamily, fontSize = size.toSp(), letterSpacing = spacing.toSp()) }
        }
    }
}

/** Text in [ink] with its hard one-cell drop shadow. */
@Composable
fun PixelText(
    text: String,
    modifier: Modifier = Modifier,
    style: TextStyle = PixelTheme.typography.body,
    ink: PixelInk = LocalPixelInk.current,
    maxLines: Int = Int.MAX_VALUE,
) {
    val cell = currentPixelCellPx().toFloat()
    // A zero blur radius gives a hard-edged shadow
    val shadow = ink.shadow?.let { Shadow(it, Offset(cell, cell), 0f) }
    BasicText(text, modifier, style.copy(color = ink.color, shadow = shadow), overflow = TextOverflow.Ellipsis, maxLines = maxLines)
}
