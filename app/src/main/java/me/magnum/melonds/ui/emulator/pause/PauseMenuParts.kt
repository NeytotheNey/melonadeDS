package me.magnum.melonds.ui.emulator.pause

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.text.format.DateFormat
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.toSize
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelInk
import me.magnum.melonds.ui.common.pixel.PixelText
import me.magnum.melonds.ui.common.pixel.PixelTheme
import me.magnum.melonds.ui.common.pixel.cellBitmap
import me.magnum.melonds.ui.common.pixel.cellSize
import me.magnum.melonds.ui.common.pixel.cellsDp
import me.magnum.melonds.ui.common.pixel.drawCellsCentered
import me.magnum.melonds.ui.common.view.PixelColors
import me.magnum.melonds.ui.common.view.PixelIcon
import me.magnum.melonds.ui.common.view.PixelIcons
import me.magnum.melonds.ui.common.view.PixelMask
import java.text.SimpleDateFormat
import android.graphics.Color as AndroidColor

private const val BADGE_INSET = 2
private const val MAX_SCREENSHOT_WIDTH = 256

/** The menu's controller focus, for the items to register with. */
internal val LocalPauseMenuFocus = staticCompositionLocalOf<PauseMenuFocus?> { null }

/** The tab the items below were composed for, which they register with. */
internal val LocalPauseMenuScreen = staticCompositionLocalOf { PauseMenuTab.GAME }

/** A menu item's controller focus, its click (which also moves the focus to it) and the modifier that tags it and tracks where it is. */
internal class MenuItem(val focused: Boolean, val onClick: () -> Unit, val modifier: Modifier)

/** Registers the item [tag] for D-pad navigation unless it's not [enabled], scrolling it into view while it has the focus. */
@Composable
internal fun rememberMenuItem(tag: String, onSelect: () -> Unit, enabled: Boolean = true): MenuItem {
    val focus = LocalPauseMenuFocus.current
    val screen = LocalPauseMenuScreen.current
    val currentOnSelect by rememberUpdatedState(onSelect)
    DisposableEffect(focus, tag, enabled, screen) {
        val handle = if (enabled) focus?.register(tag, screen) { currentOnSelect() } else null
        onDispose {
            handle?.let { focus?.unregister(tag, it) }
        }
    }
    val focused = enabled && focus?.focused == tag
    val requester = remember { BringIntoViewRequester() }
    LaunchedEffect(focused) {
        if (focused) {
            requester.bringIntoView()
        }
    }
    val modifier = remember(focus, tag) {
        Modifier
            .testTag(tag)
            .focusProperties { canFocus = false }
            .bringIntoViewRequester(requester)
            .onGloballyPositioned { focus?.setBounds(tag, Rect(it.positionInRoot(), it.size.toSize())) }
    }
    val onClick = remember(focus, tag) {
        {
            focus?.focused = tag
            currentOnSelect()
        }
    }
    return MenuItem(focused, onClick, modifier)
}

internal fun slotTag(slot: Int) = "pause_slot_$slot"

/** The States tab tag of the most recently saved slot, or of the quick slot when none is saved. */
internal fun newestSlotTag(slots: List<SaveStateSlot>): String {
    val newest = slots.filter { it.exists }.maxByOrNull { it.lastUsedDate?.time ?: 0L }
    return slotTag(newest?.slot ?: SaveStateSlot.QUICK_SAVE_SLOT)
}

@Composable
internal fun slotName(slot: SaveStateSlot): String {
    return if (slot.slot == SaveStateSlot.QUICK_SAVE_SLOT) stringResource(R.string.pause_menu_quick_slot) else stringResource(R.string.pause_menu_slot, slot.slot)
}

/** The slot's save date and time in the locale's short form, or null when the slot is empty. */
@Composable
internal fun slotDate(slot: SaveStateSlot): String? {
    val locale = LocalConfiguration.current.locales[0]
    val format = remember(locale) { SimpleDateFormat(DateFormat.getBestDateTimePattern(locale, "MMddjjmm"), locale) }
    val date = slot.lastUsedDate
    return if (slot.exists && date != null) format.format(date) else null
}

/** The slots' screenshots by slot number, loaded off the main thread; slots without one are left out. */
@Composable
internal fun rememberSlotScreenshots(slots: List<SaveStateSlot>): Map<Int, ImageBitmap> {
    val context = LocalContext.current
    val screenshots by produceState(emptyMap(), slots) {
        value = withContext(Dispatchers.IO) {
            slots.mapNotNull { slot -> slot.screenshot?.let { uri -> loadScreenshot(context, uri)?.let { slot.slot to it } } }.toMap()
        }
    }
    return screenshots
}

private fun loadScreenshot(context: Context, uri: Uri): ImageBitmap? {
    return try {
        val resolver = context.contentResolver
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
        if (bounds.outWidth <= 0 || bounds.outHeight <= 0) return null
        var sampleSize = 1
        while (bounds.outWidth / (sampleSize * 2) >= MAX_SCREENSHOT_WIDTH) {
            sampleSize *= 2
        }
        val options = BitmapFactory.Options().apply { inSampleSize = sampleSize }
        val bitmap = resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, options) } ?: return null
        topScreen(bitmap).asImageBitmap()
    } catch (e: Exception) {
        DebugLog.warn(DebugLog.TAG, "Could not load a save state screenshot", e)
        null
    }
}

// Screenshots stack both screens; the 4:3 slot picture shows the top one
private fun topScreen(bitmap: Bitmap): Bitmap {
    if (bitmap.height < bitmap.width * 3 / 2) return bitmap
    return Bitmap.createBitmap(bitmap, 0, 0, bitmap.width, bitmap.height / 2)
}

/** The controller hints along the bottom: A Select, B Back, L R Tabs, START Resume and Y Delete on a saved slot. */
@Composable
internal fun PauseHints(showTabs: Boolean, showDelete: Boolean) {
    val tiles = PixelTheme.palette.tiles
    // Wraps to a second line on narrow screens rather than squeezing the last hints
    FlowRow(
        Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(cellsDp(8)),
        verticalArrangement = Arrangement.spacedBy(cellsDp(2)),
        itemVerticalAlignment = Alignment.CenterVertically,
    ) {
        Hint(stringResource(R.string.pause_menu_hint_select)) { HintBadge("A", PixelIcons.LETTERS, PixelButtonColors.A) }
        Hint(stringResource(R.string.pause_menu_hint_back)) { HintBadge("B", PixelIcons.LETTERS, PixelButtonColors.B) }
        if (showTabs) {
            Hint(stringResource(R.string.pause_menu_hint_tabs)) {
                HintBadge("L", PixelIcons.LETTERS, tiles)
                HintBadge("R", PixelIcons.LETTERS, tiles)
            }
        }
        Hint(stringResource(R.string.pause_menu_resume)) { HintBadge("START", PixelIcons.SMALL_LETTERS, tiles) }
        // Always laid out but only shown while Y would delete the focused slot, and last, so the other hints never move or rewrap
        val deleteHint = if (showDelete) Modifier else Modifier.alpha(0f).clearAndSetSemantics {}
        Hint(stringResource(R.string.delete), deleteHint) { HintBadge("Y", PixelIcons.LETTERS, PixelButtonColors.Y) }
    }
}

@Composable
private fun Hint(label: String, modifier: Modifier = Modifier, badges: @Composable () -> Unit) {
    Row(modifier, verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(cellsDp(2))) {
        badges()
        PixelText(label, style = PixelTheme.typography.small, ink = PixelInk(PixelTheme.palette.muted, null), maxLines = 1)
    }
}

@Composable
private fun HintBadge(text: String, font: Map<Char, PixelIcon>, colors: PixelColors) {
    val glyphs = remember(text, font) { text.mapNotNull { font[it] } }
    val columns = glyphs.sumOf { it.width } + (glyphs.size - 1).coerceAtLeast(0) + 2 * BADGE_INSET
    val rows = (glyphs.maxOfOrNull { it.height } ?: 0) + 2 * BADGE_INSET
    val drawing = remember(glyphs, colors) { Modifier.drawCellsCentered(badgeBitmap(glyphs, colors, columns, rows)) }
    Spacer(Modifier.cellSize(columns, rows).then(drawing))
}

// A notched outline around a filled face with the glyphs in ink, one cell apart
private fun badgeBitmap(glyphs: List<PixelIcon>, colors: PixelColors, columns: Int, rows: Int): ImageBitmap {
    val ink = PixelMask(columns, rows)
    var left = BADGE_INSET
    glyphs.forEach { glyph ->
        for (y in 0 until glyph.height) {
            for (x in 0 until glyph.width) {
                if (glyph[x, y]) ink[left + x, BADGE_INSET + y] = true
            }
        }
        left += glyph.width + 1
    }
    return cellBitmap(columns, rows) { x, y ->
        val isEdgeColumn = x == 0 || x == columns - 1
        val isEdgeRow = y == 0 || y == rows - 1
        when {
            isEdgeColumn && isEdgeRow -> AndroidColor.TRANSPARENT
            isEdgeColumn || isEdgeRow -> colors.outline
            ink[x, y] -> colors.ink
            else -> colors.base
        }
    }
}
