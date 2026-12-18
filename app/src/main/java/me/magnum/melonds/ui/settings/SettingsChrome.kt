package me.magnum.melonds.ui.settings

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.PixelButton
import me.magnum.melonds.ui.common.pixel.PixelButtonBadge
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelHint
import me.magnum.melonds.ui.common.pixel.PixelHintRow
import me.magnum.melonds.ui.common.pixel.PixelIconImage
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.touchTargetCells
import me.magnum.melonds.ui.common.view.PixelIcons

// Sizes in cells: the screen's margin, as on the library, and the gaps around the header's texts
private const val PAGE_PADDING = 8
private const val SECTION_GAP = 4

/** Settings' header: a back tile, for touch, beside the [title] and the muted [subtitle]. */
@Composable
internal fun SettingsHeader(title: String, subtitle: String?, onBack: () -> Unit) {
    Row(
        Modifier.padding(start = cellsDp(PAGE_PADDING), top = cellsDp(PAGE_PADDING), end = cellsDp(PAGE_PADDING), bottom = cellsDp(SECTION_GAP)),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(cellsDp(SECTION_GAP)),
    ) {
        val backDescription = stringResource(R.string.pixel_hint_back)
        // A controller has B
        PixelButton(
            onClick = onBack,
            modifier = Modifier
                .testTag("settings_back")
                .semantics { contentDescription = backDescription }
                .focusProperties { canFocus = false }
                .size(cellsDp(touchTargetCells())),
        ) {
            PixelIconImage(PixelIcons.ARROW_LEFT)
        }
        Column(Modifier.weight(1f)) {
            PixelText(title, Modifier.semantics { heading() }, style = PixelTheme.typography.title, maxLines = 1)
            subtitle?.let { PixelText(it, style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1) }
        }
    }
}

/** The controller hints along the bottom of Settings; shown only while keys are in use. */
@Composable
internal fun SettingsHints() {
    PixelHintRow(Modifier.padding(start = cellsDp(PAGE_PADDING), top = cellsDp(SECTION_GAP), end = cellsDp(PAGE_PADDING), bottom = cellsDp(PAGE_PADDING))) {
        PixelHint(stringResource(R.string.pixel_hint_select)) { PixelButtonBadge("A", PixelButtonColors.A) }
        PixelHint(stringResource(R.string.pixel_hint_back)) { PixelButtonBadge("B", PixelButtonColors.B) }
    }
}
