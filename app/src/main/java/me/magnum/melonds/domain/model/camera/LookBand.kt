package me.magnum.melonds.domain.model.camera

import kotlin.math.ceil
import kotlin.math.max
import kotlin.math.min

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

/** Works out the [LookBand] to ask for; the core picks the view that holds it (LookView in renderer/LookAround.h). Not thread-safe. */
class LookBandPlanner {
    // The band last asked for, null to ask in any case
    private var asked: LookBand? = null
    private val x = Axis()
    private val y = Axis()

    /** For a new session: the next frame's band is asked for in any case. */
    fun reset() {
        asked = null
    }

    /** No band at once, for a camera that is off or can't look around: what to ask for, or null while that holds. */
    fun release(): LookBand? {
        x.reset()
        y.reset()
        return ask()
    }

    /** The band to ask for with [camera] [deltaSeconds] after the last frame, null while the last one holds; once per presented frame. */
    fun update(camera: WideCamera, deltaSeconds: Float): LookBand? {
        if (camera.lookLimits == null) {
            return release()
        }
        x.update(camera.shownPan, camera.headingPan, deltaSeconds)
        y.update(camera.shownPanY, camera.headingPanY, deltaSeconds)
        return ask()
    }

    private fun ask(): LookBand? {
        val band = LookBand(x.low, x.high, y.low, y.high)
        return if (band == asked) null else band.also { asked = it }
    }

    // The columns (or rows) needed toward the left (or top) and the other side
    private class Axis {
        var low = 0
            private set
        var high = 0
            private set
        private var secondsInMiddle = 0f

        fun reset() {
            low = 0
            high = 0
        }

        fun update(shownPan: Float, headingPan: Float, deltaSeconds: Float) {
            // The picture trails by a few frames, so a view on its way needs all from where it is to where it goes
            val heading = headingPan.coerceIn(shownPan - MAX_AHEAD, shownPan + MAX_AHEAD)
            val neededLow = ceil(-min(shownPan, heading)).toInt()
            val neededHigh = ceil(max(shownPan, heading)).toInt()
            val isInMiddle = neededLow == 0 && neededHigh == 0
            secondsInMiddle = if (isInMiddle) secondsInMiddle + deltaSeconds else 0f
            // In the middle the last band stays for a while, as the core makes its textures again without one
            if (!isInMiddle || secondsInMiddle >= HOLD_SECONDS) {
                low = neededLow
                high = neededHigh
            }
        }
    }

    companion object {
        /** How long an axis has to be in the middle for before its band goes. */
        const val HOLD_SECONDS = 2f
        // How far ahead of the shown pan a band goes, in DS pixels: within the room the core's view has besides the window
        private const val MAX_AHEAD = 48f
    }
}
