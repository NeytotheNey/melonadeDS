package me.magnum.melonds.ui.emulator.pause

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import android.text.format.DateFormat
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
import me.magnum.melonds.ui.common.pixel.PixelButtonBadge
import me.magnum.melonds.ui.common.pixel.PixelButtonColors
import me.magnum.melonds.ui.common.pixel.PixelHint
import me.magnum.melonds.ui.common.pixel.PixelHintRow
import java.text.SimpleDateFormat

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
    PixelHintRow {
        PixelHint(stringResource(R.string.pixel_hint_select)) { PixelButtonBadge("A", PixelButtonColors.A) }
        PixelHint(stringResource(R.string.pixel_hint_back)) { PixelButtonBadge("B", PixelButtonColors.B) }
        if (showTabs) {
            PixelHint(stringResource(R.string.pause_menu_hint_tabs)) {
                PixelButtonBadge("L")
                PixelButtonBadge("R")
            }
        }
        PixelHint(stringResource(R.string.pause_menu_resume)) { PixelButtonBadge("START") }
        // Always laid out but only shown while Y would delete the focused slot, and last, so the other hints never move or rewrap
        val deleteHint = if (showDelete) Modifier else Modifier.alpha(0f).clearAndSetSemantics {}
        PixelHint(stringResource(R.string.delete), deleteHint) { PixelButtonBadge("Y", PixelButtonColors.Y) }
    }
}
