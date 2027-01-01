package me.magnum.melonds.ui.emulator.launch

import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntRect
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.lerp
import androidx.compose.ui.util.lerp
import kotlin.math.abs
import kotlin.math.roundToInt

/** The display a part of the launch card is on: the activity's or the presentation's. */
internal enum class LaunchDisplay { MAIN, SECOND }

/** Where the game shows one of its screens. */
internal data class LaunchArea(val display: LaunchDisplay, val rect: IntRect)

/** The card, or the half of it above or below the hinge. */
internal enum class LaunchPart { WHOLE, TOP, BOTTOM }

/** A [part] of the card at [rect]. */
internal data class LaunchPiece(val part: LaunchPart, val rect: IntRect)

// The moments of the launch, as shares of TerminalMotion.SPLIT_MS: the card holds, jolts apart, its halves move, grow and then close
internal const val LAUNCH_HOLD_END = 0.18f
private const val JOLT_END = 0.2f
// Of the way after the glide, which gets there earlier, at about 0.326 of the time
private const val MOVE_END = 0.42f
internal const val LAUNCH_OPEN_END = 0.7f

// A fast start that slows down all the way
private val GlideEasing = CubicBezierEasing(0.5f, 1f, 0.89f, 1f)

/** The side of the closed card, an even number of pixels so both halves are the same. */
internal fun launchCardSide(size: IntSize): Int = minOf(size.width, size.height) / 4 * 2

// Of the closed card's side, as drawn
private const val CREST_SHARE = 320f / 360f

/** The side of the crest, which stays that of the closed card. */
internal fun launchCrestSide(size: IntSize): Int = (launchCardSide(size) * CREST_SHARE).roundToInt()

/** Where the crest of [side] goes for [piece]: in its middle, or with its own middle on the hinge, so each half has its share. */
internal fun launchCrestOffset(piece: LaunchPiece, side: Int): IntOffset {
    val rect = piece.rect
    val top = when (piece.part) {
        LaunchPart.WHOLE -> rect.top + ((rect.height - side) / 2f).roundToInt()
        LaunchPart.TOP -> rect.bottom - side / 2
        LaunchPart.BOTTOM -> rect.top - side / 2
    }
    return IntOffset(rect.left + ((rect.width - side) / 2f).roundToInt(), top)
}

/** How much of a piece is gone at [progress], from its top and bottom edges toward its middle. */
internal fun launchClosedShare(progress: Float): Float = glide(progress, LAUNCH_OPEN_END, 1f)

// How far a screen can be from where it was expected, in pixels, for its half to close there without a visible jump
private const val MAX_AREA_SHIFT = 8

/** Where the card closes once the game shows on [shown] (none while its views have no place yet): empty for a plain cut, when it had opened toward other places. */
internal fun launchClosingAreas(expected: List<LaunchArea>, shown: List<LaunchArea>, hasOpened: Boolean): List<LaunchArea> = when {
    shown.isEmpty() -> expected
    !hasOpened || expected.isEmpty() -> shown
    expected.size == shown.size && expected.zip(shown).all { (from, to) -> from.isNear(to) } -> shown
    else -> emptyList()
}

private fun LaunchArea.isNear(other: LaunchArea): Boolean {
    val shifts = listOf(rect.left - other.rect.left, rect.top - other.rect.top, rect.right - other.rect.right, rect.bottom - other.rect.bottom)
    return display == other.display && shifts.all { abs(it) <= MAX_AREA_SHIFT }
}

/** What [display], [size] large, shows at [progress]: the closed card until the game's [areas] are known, the DS's top one first, then its parts on their way to them. */
internal fun launchPieces(progress: Float, display: LaunchDisplay, size: IntSize, areas: List<LaunchArea>, jolt: Int): List<LaunchPiece> {
    val side = launchCardSide(size)
    val card = IntRect(IntOffset((size.width - side) / 2, (size.height - side) / 2), IntSize(side, side))
    if (areas.isEmpty() || progress < LAUNCH_HOLD_END) {
        return if (display == LaunchDisplay.MAIN) listOf(LaunchPiece(LaunchPart.WHOLE, card)) else emptyList()
    }
    if (areas.size == 1) {
        val area = areas.single().takeIf { it.display == display } ?: return emptyList()
        return listOf(LaunchPiece(LaunchPart.WHOLE, between(card, area.rect, glide(progress, LAUNCH_HOLD_END, LAUNCH_OPEN_END))))
    }
    val (top, bottom) = areas
    val hinge = card.top + side / 2
    val halves = listOf(
        Triple(LaunchPart.TOP, card.copy(bottom = hinge), top),
        Triple(LaunchPart.BOTTOM, card.copy(top = hinge), bottom),
    )
    return halves.filter { (_, _, area) -> area.display == display }.map { (part, half, area) ->
        val other = if (part == LaunchPart.TOP) bottom else top
        val path = if (other.display == display) movedApart(half, area.rect, other.rect, jolt) else half to half
        LaunchPiece(part, alongPath(progress, half, path, area.rect))
    }
}

/** Where [half] is after the jolt and after its move: along the axis on which [area] and the [other] one lie apart, over the middle of its own. */
private fun movedApart(half: IntRect, area: IntRect, other: IntRect, jolt: Int): Pair<IntRect, IntRect> {
    val apart = area.center - other.center
    return if (abs(apart.x) >= abs(apart.y)) {
        val direction = if (apart.x > 0) 1 else -1
        half.translate(direction * jolt, 0) to half.translate(area.center.x - half.center.x, 0)
    } else {
        val direction = if (apart.y > 0) 1 else -1
        half.translate(0, direction * jolt) to half.translate(0, area.center.y - half.center.y)
    }
}

private fun alongPath(progress: Float, half: IntRect, path: Pair<IntRect, IntRect>, area: IntRect): IntRect {
    val (jolted, moved) = path
    // One glide over the move and the grow, so the halves don't stop between the two
    val glided = lerp(JOLT_END, LAUNCH_OPEN_END, glide(progress, JOLT_END, LAUNCH_OPEN_END))
    return when {
        progress < JOLT_END -> between(half, jolted, share(progress, LAUNCH_HOLD_END, JOLT_END))
        glided < MOVE_END -> between(jolted, moved, share(glided, JOLT_END, MOVE_END))
        else -> between(moved, area, share(glided, MOVE_END, LAUNCH_OPEN_END))
    }
}

private fun between(from: IntRect, to: IntRect, share: Float): IntRect = lerp(from, to, share)

private fun glide(progress: Float, start: Float, end: Float): Float = GlideEasing.transform(share(progress, start, end))

private fun share(progress: Float, start: Float, end: Float): Float = ((progress - start) / (end - start)).coerceIn(0f, 1f)
