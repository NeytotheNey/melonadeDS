package me.magnum.melonds.ui.common.pixel

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.view.PixelIcons

private const val TAB_ROW_HEIGHT = 20
private const val TAB_ARROW_WIDTH = 20
private const val TAB_GAP = 5

/** The [tabs] between an L and an R tile that step through them; the step tiles take touches only. */
@Composable
fun PixelTabRow(previousTag: String, nextTag: String, onStep: (Int) -> Unit, modifier: Modifier = Modifier, tabs: @Composable RowScope.() -> Unit) {
    Row(
        modifier.fillMaxWidth().height(cellsDp(pixelTileCells(TAB_ROW_HEIGHT, PixelTheme.typography.body))),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(cellsDp(TAB_GAP)),
    ) {
        TabArrow('L', stringResource(R.string.pixel_previous_tab), previousTag) { onStep(-1) }
        tabs()
        TabArrow('R', stringResource(R.string.pixel_next_tab), nextTag) { onStep(1) }
    }
}

@Composable
private fun TabArrow(letter: Char, description: String, tag: String, onClick: () -> Unit) {
    PixelButton(
        onClick = onClick,
        modifier = Modifier
            .testTag(tag)
            .focusProperties { canFocus = false }
            .semantics { contentDescription = description }
            .width(cellsDp(TAB_ARROW_WIDTH))
            .fillMaxHeight(),
    ) {
        PixelIconImage(PixelIcons.LETTERS.getValue(letter))
    }
}
