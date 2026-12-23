package me.magnum.melonds.ui.emulator.pause

import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.coerceIn
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.lerp
import me.magnum.melonds.ui.common.terminal.MAX_MONO_FONT_SCALE
import me.magnum.melonds.ui.common.terminal.TerminalHint

private val SIDE_BY_SIDE_MIN_WIDTH = 600.dp

// The space the two layouts were drawn for
private val LANDSCAPE_WIDTH = 1280.dp
private val LANDSCAPE_HEIGHT = 720.dp
private val PORTRAIT_WIDTH = 412.dp
private val PORTRAIT_HEIGHT = 915.dp

private const val MIN_SCALE = 0.5f
private const val MAX_SCALE = 1.5f

// How much more than the width the big pieces may grow, for a tall screen like the Duo's lower one
private const val TALL_GROWTH = 1.35f

// Below LANDSCAPE_HEIGHT the title and gaps shrink, down to their smallest at this height
private val LOW_HEIGHT = 480.dp

// The title's box is 12 of its font's pixels tall
private const val TITLE_BOX = 0.657f

/** Sizes and places of the pause menu's parts, measured from the edges of the space that is safe to draw in. */
internal class PauseMenuLayout(
    /** The frame beside the menu instead of on top of it. */
    val sideBySide: Boolean,
    /** The frame's width beside the menu, or its height on top of it. */
    val frameExtent: Dp,
    val titleStart: Dp,
    val titleTop: Dp,
    val titleSize: Dp,
    val titleOffset: Dp,
    val bodyStart: Dp,
    val bodyTop: Dp,
    val bodyEnd: Dp,
    /** Between the header, the tabs, the open tab and the hints. */
    val gap: Dp,
    /** How far Resume reaches over the frame. */
    val resumeOverlap: Dp,
    val resumeHeight: Dp,
    val resumeSize: Dp,
    val resumeCut: Dp,
    val rowHeight: Dp,
)

/** The layout for the space the menu gets: the frame beside it in a wide one, on top of it in any other. */
internal fun pauseMenuLayout(width: Dp, height: Dp): PauseMenuLayout {
    return if (width >= SIDE_BY_SIDE_MIN_WIDTH && width >= height) landscapeLayout(width, height) else portraitLayout(width, height)
}

private fun landscapeLayout(width: Dp, height: Dp): PauseMenuLayout {
    val across = (width / LANDSCAPE_WIDTH).coerceIn(MIN_SCALE, MAX_SCALE)
    val scale = minOf(across * TALL_GROWTH, height / LANDSCAPE_HEIGHT).coerceIn(MIN_SCALE, MAX_SCALE)
    // The title gives way faster than the rest, as the rows under it can't get smaller than a finger
    val roominess = ((height - LOW_HEIGHT) / (LANDSCAPE_HEIGHT - LOW_HEIGHT)).coerceIn(0f, 1f)
    val growth = minOf(across * TALL_GROWTH, maxOf(height / LANDSCAPE_HEIGHT, 1f)).coerceAtMost(MAX_SCALE)
    val titleSize = lerp(72.dp, 168.dp * growth, roominess)
    val titleTop = lerp(6.dp, 34.dp * growth, roominess)
    return PauseMenuLayout(
        sideBySide = true,
        frameExtent = 480.dp * across,
        titleStart = 392.dp * across,
        titleTop = titleTop,
        titleSize = titleSize,
        titleOffset = titleSize / 14,
        bodyStart = 530.dp * across,
        bodyTop = titleTop + titleSize * TITLE_BOX + lerp(2.dp, 5.6.dp * growth, roominess),
        bodyEnd = 20.dp,
        gap = lerp(8.dp, 12.dp, roominess),
        resumeOverlap = 110.dp * across,
        resumeHeight = 142.dp * scale,
        resumeSize = 132.dp * scale,
        resumeCut = 40.dp * scale,
        rowHeight = (88.dp * scale).coerceIn(88.dp, 96.dp),
    )
}

private fun portraitLayout(width: Dp, height: Dp): PauseMenuLayout {
    val scale = minOf(width / PORTRAIT_WIDTH, height / PORTRAIT_HEIGHT).coerceIn(MIN_SCALE, MAX_SCALE)
    return PauseMenuLayout(
        sideBySide = false,
        frameExtent = 236.dp * scale,
        titleStart = 7.dp,
        titleTop = 189.dp * scale,
        titleSize = 134.dp * scale,
        titleOffset = 9.dp * scale,
        bodyStart = 12.dp,
        bodyTop = 296.dp * scale,
        bodyEnd = 12.dp,
        gap = 12.dp,
        resumeOverlap = 0.dp,
        resumeHeight = 128.dp * scale,
        resumeSize = 108.dp * scale,
        resumeCut = 40.dp * scale,
        rowHeight = (96.dp * scale).coerceIn(64.dp, 96.dp),
    )
}

private val MIN_SLOT_HEIGHT = 110.dp

// The least in a grid that scrolls anyway
private val MIN_SCROLLED_SLOT_HEIGHT = 100.dp

// A slot card's name line and paddings under its 4:3 picture
private val SLOT_LABEL_HEIGHT = 40.dp
internal val SLOT_GAP = 8.dp

/** How much of the next row a grid that scrolls shows under its last whole one, so its edge reads as more to come. */
internal val SCROLL_PEEK = 24.dp

/** The height of a slot card so that [rows] of them fill [room], but no taller than its picture needs and not too low to see it. */
internal fun slotCardHeight(cardWidth: Dp, rows: Int, room: Dp): Dp {
    return minOf(naturalSlotHeight(cardWidth), maxOf(fittingSlotHeight(rows, room), MIN_SLOT_HEIGHT))
}

private fun naturalSlotHeight(cardWidth: Dp): Dp = cardWidth * 3 / 4 + SLOT_LABEL_HEIGHT

private fun fittingSlotHeight(rows: Int, room: Dp): Dp = (room - SLOT_GAP * (rows - 1)) / rows

/** As [slotCardHeight], but when [rows] don't all fit, the ones in view are whole and the next one shows by [SCROLL_PEEK]. */
internal fun slotGridCardHeight(cardWidth: Dp, rows: Int, room: Dp): Dp {
    if (fittingSlotHeight(rows, room) >= MIN_SLOT_HEIGHT) return slotCardHeight(cardWidth, rows, room)
    val whole = ((room - SCROLL_PEEK) / (MIN_SCROLLED_SLOT_HEIGHT + SLOT_GAP)).toInt().coerceIn(1, rows)
    val height = (room - SCROLL_PEEK) / whole - SLOT_GAP
    return minOf(naturalSlotHeight(cardWidth), maxOf(height, MIN_SCROLLED_SLOT_HEIGHT))
}

/** [card], or a little less when [rows] of them under the parts [above] fit in [room] but not once each part is rounded to whole pixels. */
internal fun Density.cardHeightInPixels(card: Dp, rows: Int, above: List<Dp>, room: Dp): Dp {
    val height = above.fold(0.dp, Dp::plus) + card * rows + SLOT_GAP * (rows - 1)
    // Without cards nothing gives way, and what is too tall already scrolls
    if (rows == 0 || height > room + 0.1f.dp) return card
    val over = above.sumOf { it.roundToPx() } + card.roundToPx() * rows + SLOT_GAP.roundToPx() * (rows - 1) - room.roundToPx()
    return if (over <= 0) card else (card.roundToPx() - (over + rows - 1) / rows).toDp()
}

/** The heights on the Game tab, with one of [buttons] for each row of them; without [showsDates] the cards have room for the slots' names only. */
internal class GameTabHeights(val resume: Dp, val gap: Dp, val buttons: List<Dp>, val buttonGap: Dp, val card: Dp, val showsDates: Boolean = true) {
    /** Everything over the cards, spaces included. */
    val partsAboveCards get() = listOf(resume, gap) + buttons + List((buttons.size - 1).coerceAtLeast(0)) { buttonGap } + gap
    val aboveCards get() = partsAboveCards.fold(0.dp, Dp::plus)

    fun withCard(height: Dp) = GameTabHeights(resume, gap, buttons, buttonGap, height, showsDates)
}

/** The quick slots' cards: their [width], and what the name and date under the picture take together and the name alone. */
internal class QuickSlotSize(val width: Dp, val datedLabel: Dp, val nameLabel: Dp)

private val MIN_RESUME_HEIGHT = 48.dp
internal val BUTTON_HEIGHT = 60.dp
private val MIN_PICTURE_HEIGHT = 37.dp

/** The Game tab as drawn where [room] has the height for it, else everything shrinks alike, down to [minButtons]; the dates go before the quick [slots] would have to scroll. */
internal fun fitGameTab(room: Dp, resume: Dp, minButtons: List<Dp>, slots: QuickSlotSize?): GameTabHeights {
    fun heights(share: Float, label: Dp, showsDates: Boolean) = GameTabHeights(
        resume = lerp(minOf(MIN_RESUME_HEIGHT, resume), resume, share),
        gap = lerp(8.dp, 10.dp, share),
        buttons = minButtons.map { lerp(it, maxOf(it, BUTTON_HEIGHT), share) },
        buttonGap = lerp(6.dp, 8.dp, share),
        card = if (slots == null) 0.dp else (label + MIN_PICTURE_HEIGHT).let { lerp(it, maxOf(it, MIN_SLOT_HEIGHT), share) },
        showsDates = showsDates,
    )
    fun lowest(label: Dp) = heights(0f, label, true).let { it.aboveCards + it.card }

    val showsDates = slots == null || lowest(slots.datedLabel) <= room
    val label = if (slots == null) 0.dp else if (showsDates) slots.datedLabel else slots.nameLabel
    val low = lowest(label)
    val full = heights(1f, label, showsDates)
    val share = ((room - low) / (full.aboveCards + full.card - low)).coerceIn(0f, 1f)
    val fitted = heights(share, label, showsDates)
    return when {
        slots == null || share in 0.001f..0.999f -> fitted
        share > 0.5f -> fitted.withCard(slotCardHeight(slots.width, 1, room - fitted.aboveCards).coerceAtLeast(fitted.card))
        low <= room -> fitted
        // They scroll, so the names have room again and the edge cuts through the pictures, not through the text
        else -> heights(0f, slots.datedLabel, true).let { it.withCard(maxOf(MIN_SLOT_HEIGHT, room - it.aboveCards + slots.datedLabel)) }
    }
}

/** How many buttons go in each row of the Game tab: two, or three in the first of two rows when five have the [wide] room for it. */
internal fun actionRows(count: Int, wide: Boolean): List<Int> {
    if (wide && count == 5) return listOf(3, 2)
    return List(count / 2) { 2 } + List(count % 2) { 1 }
}

private const val MENU_ROWS = 4

/** The height of a Tools or System row so that four of them fit in [room], but not under what its two lines take. */
internal fun fitMenuRow(full: Dp, room: Dp): Dp = ((room - 2.dp) / MENU_ROWS).coerceIn(56.dp, full)

// JetBrains Mono's characters are all this wide, as a share of the font size
private const val MONO_ADVANCE = 0.6f
private const val MONO_LINE = 1.32f

/** The width of [characters] of mono text [size] dp large with [spacing] em between them. */
internal fun monoWidth(characters: Int, size: Float, spacing: Float, fontScale: Float): Dp {
    return (characters * size * (MONO_ADVANCE + spacing) * fontScale.coerceAtMost(MAX_MONO_FONT_SCALE)).dp
}

/** The height of [lines] lines of mono text [size] dp large. */
internal fun monoHeight(lines: Int, size: Float, fontScale: Float): Dp = (lines * size * MONO_LINE * fontScale.coerceAtMost(MAX_MONO_FONT_SCALE)).dp

/** Whether [tabs] tabs keep a label of [longestLabel] characters whole in [width] with the L and R boxes beside them. */
internal fun tabStepsFit(width: Dp, tabs: Int, longestLabel: Int, fontScale: Float): Boolean {
    val gap = 6.dp
    val steps = (44.dp + gap) * 2
    return (width - steps - gap * (tabs - 1)) / tabs >= monoWidth(longestLabel, 13f, 0.06f, fontScale) + 16.dp
}

/** Leaves out hints until the rest fit on one line of [width], in the order of the keys in [spare]; what the screen says elsewhere is spare. */
internal fun fitHints(hints: List<TerminalHint>, spare: List<String>, width: Dp, fontScale: Float): List<TerminalHint> {
    fun lineWidth(line: List<TerminalHint>): Dp {
        val words = line.fold(0.dp) { sum, hint -> sum + monoWidth(hint.key.length + hint.label.length, 12f, 0f, fontScale) + 7.dp }
        return words + 18.dp * (line.size - 1)
    }
    var line = hints
    for (key in spare) {
        if (lineWidth(line) <= width) break
        line = line.filter { it.key != key }
    }
    return line
}

// The characters of a slot's name and of its short and full date, the way they come out longest
private const val LONGEST_SLOT_NAME = 6
private const val BRIEF_DATE = 8
private const val FULL_DATE = 14

// A card's paddings beside its name, and the space between the name and the date
private val SLOT_LABEL_SIDES = 20.dp
private val SLOT_NAME_GAP = 6.dp

// Card widths are rounded to pixels
private val WIDTH_SLACK = 1.dp

/** Whether a slot card [width] wide shows its whole name, alone in its line. */
private fun slotNameFits(width: Dp, fontScale: Float): Boolean {
    return width - SLOT_LABEL_SIDES - SLOT_NAME_GAP - WIDTH_SLACK >= monoWidth(LONGEST_SLOT_NAME, 12f, 0f, fontScale)
}

/** Whether a slot card [width] wide has its name and a [full] or short date in one line. */
internal fun slotDateFits(width: Dp, full: Boolean, fontScale: Float): Boolean {
    return width - SLOT_LABEL_SIDES - SLOT_NAME_GAP - WIDTH_SLACK >= monoWidth(LONGEST_SLOT_NAME + if (full) FULL_DATE else BRIEF_DATE, 12f, 0f, fontScale)
}

/** The columns of the quick slots and the space between them. */
internal class QuickSlotGrid(val columns: Int, val gap: Dp) {
    fun cardWidth(width: Dp): Dp = (width - gap * (columns - 1)) / columns
}

/** Four quick slots in a row where [width] keeps their names whole, moved closer together if that does it, else two. */
internal fun quickSlotGrid(width: Dp, fontScale: Float): QuickSlotGrid {
    return listOf(SLOT_GAP, SLOT_GAP / 2).map { QuickSlotGrid(QUICK_STRIP_SIZE, it) }.firstOrNull { slotNameFits(it.cardWidth(width), fontScale) } ?: QuickSlotGrid(2, SLOT_GAP)
}

/** A slot card's height without its picture, for [lines] lines under it. */
internal fun slotLabelHeight(lines: Int, fontScale: Float): Dp = 21.dp + monoHeight(lines, 12f, fontScale)
