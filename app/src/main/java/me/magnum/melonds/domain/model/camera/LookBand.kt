package me.magnum.melonds.domain.model.camera

import me.magnum.melonds.domain.model.SCREEN_HEIGHT
import me.magnum.melonds.domain.model.SCREEN_WIDTH
import kotlin.math.ceil
import kotlin.math.max

/** What a DS game's camera needs drawn past the zoom step's view while it looks around: columns and rows more on each side, negative for fewer. */
data class LookBand(val left: Int = 0, val right: Int = 0, val top: Int = 0, val bottom: Int = 0) {
    companion object {
        val NONE = LookBand()
    }
}

/** How far past each side of the DS screen the core can draw for the camera. */
data class LookLimits(val left: Int, val right: Int, val rows: Int) {
    companion object {
        /** From MelonEmulator.getLookLimits: left, right and rows from the lowest byte up, then a 1; null for 0, no looking around. */
        fun unpack(packed: Int): LookLimits? {
            return if (packed == 0) null else LookLimits(packed and 0xFF, packed shr 8 and 0xFF, packed shr 16 and 0xFF)
        }
    }
}

/** Works out the [LookBand] to ask for, in steps that grow at once and shrink late, as each change makes the core's textures again; not thread-safe. */
class LookBandPlanner {
    // The band last asked for, null to ask in any case
    private var asked: LookBand? = null
    // Frames in a row that needed less than that
    private var smallerFrames = 0
    private var lastHeadingX = 0f
    private var lastHeadingY = 0f

    /** For a new session: the next frame's band is asked for in any case. */
    fun reset() {
        asked = null
        smallerFrames = 0
    }

    /** No band at once, for a camera that is off or can't look around: what to ask for, or null while that holds. */
    fun release(): LookBand? {
        smallerFrames = 0
        return if (asked == LookBand.NONE) null else LookBand.NONE.also { asked = it }
    }

    /** The band to ask for with [camera] in a layout [showWidth] wide drawn for [renderZoom], null while the last one holds; once per presented frame. */
    fun update(camera: WideCamera, showWidth: Int, renderZoom: Float): LookBand? {
        val limits = camera.lookLimits ?: return release()
        val wing = (showWidth * renderZoom - SCREEN_WIDTH) / 2f
        val margin = (SCREEN_HEIGHT * renderZoom - SCREEN_HEIGHT) / 2f
        val headingX = camera.headingPan
        val headingY = camera.headingPanY
        // The picture trails by a few frames, so a view on its way needs all from where it is to where it goes
        val left = sideFor(-minOf(camera.shownPan, headingX), headingX < lastHeadingX, wing, limits.left)
        val right = sideFor(maxOf(camera.shownPan, headingX), headingX > lastHeadingX, wing, limits.right)
        val top = sideFor(-minOf(camera.shownPanY, headingY), headingY < lastHeadingY, margin, limits.rows)
        val bottom = sideFor(maxOf(camera.shownPanY, headingY), headingY > lastHeadingY, margin, limits.rows)
        lastHeadingX = headingX
        lastHeadingY = headingY

        val last = asked ?: return LookBand(left, right, top, bottom).also { asked = it }
        if (left > last.left || right > last.right || top > last.top || bottom > last.bottom) {
            smallerFrames = 0
            return LookBand(maxOf(left, last.left), maxOf(right, last.right), maxOf(top, last.top), maxOf(bottom, last.bottom)).also { asked = it }
        }
        val isSmaller = left < last.left || right < last.right || top < last.top || bottom < last.bottom
        smallerFrames = if (isSmaller) smallerFrames + 1 else 0
        if (smallerFrames < HOLD_FRAMES) {
            return null
        }
        smallerFrames = 0
        return LookBand(left, right, top, bottom).also { asked = it }
    }

    // A side for a view [pan] toward it, with room ahead while that [isGrowing]: from without the [edge] the zoom step has there up to [limit] past the DS screen
    private fun sideFor(pan: Float, isGrowing: Boolean, edge: Float, limit: Int): Int {
        val needed = if (isGrowing) pan + STEP else pan
        val stepped = ceil(needed / STEP).toInt() * STEP
        return stepped.coerceIn(-ceil(edge).toInt(), max(0, ceil(limit - edge).toInt()))
    }

    companion object {
        // In DS pixels, the band's steps and the room ahead of a moving view
        const val STEP = 32
        // Frames a smaller band has to be enough for before it's asked for
        const val HOLD_FRAMES = 30
    }
}
