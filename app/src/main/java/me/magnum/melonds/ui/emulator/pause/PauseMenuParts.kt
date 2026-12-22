package me.magnum.melonds.ui.emulator.pause

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.text.format.DateFormat
import android.text.format.DateUtils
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
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.focusProperties
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.toSize
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import me.magnum.melonds.R
import me.magnum.melonds.domain.model.SaveStateSlot
import me.magnum.melonds.impl.diagnostics.DebugLog
import me.magnum.melonds.ui.common.terminal.TerminalHint
import java.text.SimpleDateFormat

private const val MAX_SCREENSHOT_WIDTH = 256

/** The menu's controller focus, for the items to register with. */
internal val LocalPauseMenuFocus = staticCompositionLocalOf<PauseMenuFocus?> { null }

/** The tab the items below were composed for, which they register with. */
internal val LocalPauseMenuScreen = staticCompositionLocalOf { PauseMenuTab.GAME }

/** A menu item's controller focus, its click (which also moves the focus to it) and the modifier that tags it and tracks where it is. */
internal class MenuItem(val focused: Boolean, val onClick: () -> Unit, val modifier: Modifier)

/** Registers the item [tag] for D-pad navigation unless it's not [enabled], scrolling it into view while it has the focus; the D-pad aims from the first [aimShare] of its width. */
@Composable
internal fun rememberMenuItem(tag: String, onSelect: () -> Unit, enabled: Boolean = true, aimShare: Float = 1f): MenuItem {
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
    // Not a state, since nothing is drawn from it
    val size = remember { arrayOf(IntSize.Zero) }
    val edge = with(LocalDensity.current) { SCROLL_EDGE.toPx() }
    LaunchedEffect(focused) {
        if (focused) {
            // With room around it, so the faded edge of the list doesn't lie over the item
            val item = size[0].toSize()
            requester.bringIntoView(if (item.isEmpty()) null else Rect(0f, -edge, item.width, item.height + edge))
        }
    }
    val isRtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    val modifier = remember(focus, tag, aimShare, isRtl) {
        Modifier
            .testTag(tag)
            .focusProperties { canFocus = false }
            .bringIntoViewRequester(requester)
            .onGloballyPositioned {
                size[0] = it.size
                focus?.setBounds(tag, aimBounds(it.positionInRoot(), it.size.toSize(), aimShare, isRtl))
            }
    }
    val onClick = remember(focus, tag) {
        {
            focus?.focused = tag
            currentOnSelect()
        }
    }
    return MenuItem(focused, onClick, modifier)
}

/** The first [share] of an item's width, from its right edge in a right-to-left layout. */
internal fun aimBounds(position: Offset, size: Size, share: Float, isRtl: Boolean): Rect {
    val width = size.width * share
    val left = if (isRtl) position.x + size.width - width else position.x
    return Rect(Offset(left, position.y), Size(width, size.height))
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

/** The slot's save date and time in the locale's short form, or null when the slot is empty; [brief] is the time for a save of today and the date for an older one. */
@Composable
internal fun slotDate(slot: SaveStateSlot, brief: Boolean): String? {
    val locale = LocalConfiguration.current.locales[0]
    val date = slot.lastUsedDate?.takeIf { slot.exists } ?: return null
    val skeleton = if (!brief) "MMddjjmm" else if (DateUtils.isToday(date.time)) "jjmm" else "MMdd"
    val format = remember(locale, skeleton) { SimpleDateFormat(DateFormat.getBestDateTimePattern(locale, skeleton), locale) }
    return format.format(date)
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

/** The controller hints for along the bottom: A Select, B Back, L R Tabs, START Resume and Y Delete on a saved slot. */
@Composable
internal fun pauseHints(showTabs: Boolean, showDelete: Boolean): List<TerminalHint> {
    return listOfNotNull(
        // First, so the room it keeps while hidden is at the open end of the row
        TerminalHint("Y", stringResource(R.string.delete), shown = showDelete),
        TerminalHint("A", stringResource(R.string.pixel_hint_select)),
        TerminalHint("B", stringResource(R.string.pixel_hint_back)),
        if (showTabs) TerminalHint("L R", stringResource(R.string.pause_menu_hint_tabs)) else null,
        TerminalHint("START", stringResource(R.string.pause_menu_resume)),
    )
}
