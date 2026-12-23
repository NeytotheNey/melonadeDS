package me.magnum.melonds.ui.romdetails.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.focusable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.selectableGroup
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.key.Key
import androidx.compose.ui.input.key.KeyEventType
import androidx.compose.ui.input.key.key
import androidx.compose.ui.input.key.onKeyEvent
import androidx.compose.ui.input.key.type
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import coil.compose.AsyncImage
import coil.request.ImageRequest
import me.magnum.melonds.R
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.CONTROL_HEIGHT
import me.magnum.melonds.ui.common.terminal.ControlLook
import me.magnum.melonds.ui.common.terminal.TerminalText
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.controlBox
import me.magnum.melonds.ui.common.terminal.spaced
import me.magnum.melonds.ui.common.terminal.terminalCaps
import me.magnum.melonds.ui.romdetails.model.AchievementSetUiModel

/** The game's achievement sets as segments; the row is one stop for keys, where left and right pick a set. */
@Composable
fun AchievementsMultiSetTabRow(
    sets: List<AchievementSetUiModel>,
    selectedSetId: Long,
    onSetSelected: (Long) -> Unit,
) {
    val selectedSetIndex = sets.indexOfFirst { it.setId == selectedSetId }.coerceAtLeast(0)
    val focus = rememberPixelFocus()
    val listState = rememberLazyListState(initialFirstVisibleItemIndex = selectedSetIndex)
    val isRtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    LaunchedEffect(selectedSetIndex) {
        val shown = listState.layoutInfo.visibleItemsInfo.firstOrNull { it.index == selectedSetIndex }
        val isWhole = shown != null && shown.offset >= 0 && shown.offset + shown.size <= listState.layoutInfo.viewportEndOffset
        if (!isWhole) listState.animateScrollToItem(selectedSetIndex)
    }

    LazyRow(
        modifier = Modifier
            .then(focus.modifier)
            .onKeyEvent { keyEvent ->
                val indexOffset = when (keyEvent.key) {
                    Key.DirectionLeft -> if (isRtl) 1 else -1
                    Key.DirectionRight -> if (isRtl) -1 else 1
                    else -> 0
                }
                val newSet = sets.getOrNull(selectedSetIndex + indexOffset)
                if (keyEvent.type != KeyEventType.KeyDown || indexOffset == 0 || newSet == null) return@onKeyEvent false
                onSetSelected(newSet.setId)
                true
            }
            .focusable()
            .selectableGroup()
            .padding(vertical = 12.dp),
        state = listState,
        contentPadding = PaddingValues(horizontal = 16.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp, Alignment.CenterHorizontally),
    ) {
        items(sets) { set ->
            val isSelected = set.setId == selectedSetId
            SetSegment(set, isSelected, isFocused = isSelected && focus.showsRing, onClick = { onSetSelected(set.setId) })
        }
    }
}

@Composable
private fun SetSegment(set: AchievementSetUiModel, isSelected: Boolean, isFocused: Boolean, onClick: () -> Unit) {
    val colors = TerminalTheme.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed by interactionSource.collectIsPressedAsState()
    val look = if (isSelected) {
        ControlLook(colors.selected, colors.selected, colors.onSelected, solid = true)
    } else {
        ControlLook(if (pressed) colors.pressed else Color.Transparent, colors.segmentLine, if (pressed) colors.ink else colors.segmentText)
    }
    Row(
        Modifier
            .controlBox(look, isFocused, colors.ink)
            .focusProperties { canFocus = false }
            .selectable(isSelected, interactionSource, indication = null, role = Role.Tab, onClick = onClick)
            .heightIn(min = CONTROL_HEIGHT)
            .widthIn(max = 320.dp)
            .padding(horizontal = 14.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (LocalInspectionMode.current) {
            Box(Modifier.size(24.dp).background(Color.Gray))
        } else {
            AsyncImage(
                modifier = Modifier.size(24.dp),
                model = ImageRequest.Builder(LocalContext.current).data(set.setIcon.toString()).build(),
                contentDescription = null,
            )
        }
        val title = set.setTitle ?: stringResource(R.string.ra_base_set)
        TerminalText(title.terminalCaps(), style = TerminalTheme.typography.mono13.spaced(), color = look.ink, maxLines = 2)
    }
}
