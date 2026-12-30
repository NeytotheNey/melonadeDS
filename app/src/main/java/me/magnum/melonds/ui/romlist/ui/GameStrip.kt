package me.magnum.melonds.ui.romlist.ui

import android.content.res.Configuration.UI_MODE_NIGHT_YES
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.gestures.LocalBringIntoViewSpec
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.DpSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp
import coil.size.Scale
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.rom.GameCover
import me.magnum.melonds.domain.model.rom.Rom
import me.magnum.melonds.domain.model.rom.RomMetadataSnapshot
import me.magnum.melonds.ui.common.PaddedListBringIntoViewSpec
import me.magnum.melonds.ui.common.component.romlist.FramedCover
import me.magnum.melonds.ui.common.component.romlist.GameArtSource
import me.magnum.melonds.ui.common.component.romlist.GameEmblem
import me.magnum.melonds.ui.common.component.romlist.focusKey
import me.magnum.melonds.ui.common.component.romlist.rememberCover
import me.magnum.melonds.ui.common.component.romlist.rememberReturningFocusRequester
import me.magnum.melonds.ui.common.component.romlist.rememberTint
import me.magnum.melonds.ui.common.component.romlist.reportsRomFocus
import me.magnum.melonds.ui.common.pixel.rememberPixelFocus
import me.magnum.melonds.ui.common.terminal.TerminalTheme
import me.magnum.melonds.ui.common.terminal.linePx
import me.magnum.melonds.ui.common.terminal.terminalBox
import me.magnum.melonds.ui.romlist.LibraryTab
import me.magnum.melonds.ui.romlist.ui.preview.LibraryPreviewTheme
import me.magnum.melonds.ui.romlist.ui.preview.PreviewRomLibrary

private val MAX_WIDE_CHIP = 96.dp
private val TALL_CHIP = 66.dp
private val CHIP_ART_GAP = 8.dp

// How much bigger the selected game's cover is, and its chip wider
private val SELECTED_GROWTH = 8.dp

/** What a tap and a long press on a game do. */
internal class GameActions(val onTap: (Rom) -> Unit, val onSettings: (Rom) -> Unit)

/** All games of [page] as chips in a row, of which only those in sight are composed; the one with [selectedKey], which is a bit bigger, stays in view; the first one starts after [startInset], while others pass under it. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun GameStrip(
    page: LibraryPage,
    selectedKey: () -> String?,
    metadata: RomMetadataSnapshot,
    art: GameArtSource,
    actions: GameActions,
    sizes: LibrarySizes,
    resultsKey: Any?,
    onFastScroll: (GameScroller) -> Unit,
    modifier: Modifier = Modifier,
    startInset: Dp = 0.dp,
) {
    val roms = page.roms.orEmpty()
    val listState = rememberLazyListState()
    KeepAtTop(resultsKey, roms, { listState.firstVisibleItemIndex == 0 && listState.firstVisibleItemScrollOffset == 0 }) { listState.requestScrollToItem(0) }
    val colors = TerminalTheme.colors
    val line = if (colors.dark) colors.line else colors.ink
    val artSize = sizes.strip - CHIP_ART_GAP * 2
    BoxWithConstraints(modifier.fillMaxWidth().height(sizes.strip).background(colors.ground)) {
        // A short library fills the strip
        val chip = if (sizes.isWide) ((maxWidth - startInset - SELECTED_GROWTH) / roms.size.coerceAtLeast(1)).coerceIn(artSize + CHIP_ART_GAP, MAX_WIDE_CHIP) else TALL_CHIP
        val chipPx = with(LocalDensity.current) { chip.toPx() }
        // The neighbors stay in sight, so there is always one to tap
        val scroller = rememberGameScroller(listState)
        KeepSelectedInView(scroller, page, selectedKey, margin = chipPx.toInt())
        val insetPx = with(LocalDensity.current) { startInset.toPx() }
        val isRtl = LocalLayoutDirection.current == LayoutDirection.Rtl
        val bringIntoViewSpec = remember(chipPx, insetPx, isRtl) { PaddedListBringIntoViewSpec(chipPx + if (isRtl) 0f else insetPx, chipPx + if (isRtl) insetPx else 0f) }
        CompositionLocalProvider(LocalBringIntoViewSpec provides bringIntoViewSpec) {
            LazyRow(Modifier.fillMaxSize().testTag("library_strip").tellsFastScroll(scroller, onFastScroll), state = listState, contentPadding = PaddingValues(start = startInset)) {
                items(roms, key = { it.focusKey }) { rom ->
                    val key = rom.focusKey
                    val romMetadata = metadata.metadataFor(rom)
                    // Only the chips that change recompose
                    val isSelected by remember(key, selectedKey) { derivedStateOf { selectedKey() == key } }
                    GameChip(
                        rom = rom,
                        title = romMetadata.displayTitle(rom),
                        cover = romMetadata.cover,
                        isSelected = isSelected,
                        art = art,
                        actions = actions,
                        artSize = artSize,
                        modifier = Modifier.width(if (isSelected) chip + SELECTED_GROWTH else chip).fillMaxHeight(),
                    )
                }
            }
        }
        // Over the chips, which reach the edges
        Box(Modifier.fillMaxSize().stripLines(line, hasBottomLine = !sizes.isWide))
    }
}

private fun Modifier.stripLines(color: Color, hasBottomLine: Boolean): Modifier = topLine(color).drawBehind {
    val line = linePx()
    if (hasBottomLine) drawRect(color, topLeft = Offset(0f, size.height - line), size = size.copy(height = line))
}

/** Makes a picture of [rom] a button for its [actions], read out by its [title]. */
@Composable
internal fun Modifier.gameButton(rom: Rom, title: String, isSelected: Boolean, actions: GameActions): Modifier = combinedClickable(
    interactionSource = null,
    indication = null,
    onClickLabel = stringResource(if (isSelected) R.string.play else R.string.pixel_hint_select),
    role = Role.Button,
    onLongClickLabel = stringResource(R.string.rom_tile_settings),
    onLongClick = { actions.onSettings(rom) },
    onClick = { actions.onTap(rom) },
).semantics {
    contentDescription = title
    selected = isSelected
}

/** One game of the strip on black in its tint, or in black on its tint; the selected one has the two swapped. */
@Composable
private fun GameChip(rom: Rom, title: String, cover: GameCover?, isSelected: Boolean, art: GameArtSource, actions: GameActions, artSize: Dp, modifier: Modifier) {
    val colors = TerminalTheme.colors
    val tint = rememberTint(rom, art, if (colors.dark) colors.dim else colors.ground)
    val focus = rememberPixelFocus()
    val isTintGround = isSelected == colors.dark
    val ink = if (isTintGround) (if (colors.dark) colors.onAccent else colors.ink) else tint.value
    // Black on the tint would leave too little of it to tell the selected game
    val hasLightRing = colors.dark && isSelected
    Box(
        modifier
            .reportsRomFocus(rom)
            .focusRequester(rememberReturningFocusRequester(rom))
            .then(focus.modifier)
            .drawBehind { drawRect(if (isTintGround) tint.value else if (colors.dark) colors.ground else colors.ink) }
            .then(if (focus.showsRing) Modifier.terminalBox(border = if (hasLightRing) colors.text else ink, borderWidth = 2.dp, borderInset = if (hasLightRing) 0.dp else 1.dp) else Modifier)
            .gameButton(rom, title, isSelected, actions),
        contentAlignment = Alignment.Center,
    ) {
        val selectedSize = artSize + SELECTED_GROWTH
        val size = if (isSelected) selectedSize else artSize
        // One picture for both sizes, so that a new selection has nothing to load
        val picture = rememberCover(cover, DpSize(selectedSize, selectedSize), Scale.FILL)
        if (picture != null) {
            FramedCover(picture, ink, borderWidth = 1.dp, Modifier.size(size))
        } else {
            GameEmblem(rom, title, art, ink, Modifier.size(size))
        }
    }
}

@Preview(widthDp = 900)
@Preview(widthDp = 900, uiMode = UI_MODE_NIGHT_YES)
@Composable
private fun PreviewStripOfManyGames() {
    val roms = remember { PreviewRomLibrary.manyRoms(500) }
    val selected = remember { mutableStateOf(roms[250].focusKey) }
    LibraryPreviewTheme {
        GameStrip(
            page = remember { LibraryPage(LibraryTab.ALL, hasRomsBeforeFilter = true, roms) },
            selectedKey = { selected.value },
            metadata = RomMetadataSnapshot.EMPTY,
            art = GameArtSource.Preview,
            actions = GameActions(onTap = { selected.value = it.focusKey }, onSettings = {}),
            sizes = librarySizes(1280.dp, 720.dp),
            resultsKey = null,
            onFastScroll = {},
        )
    }
}
