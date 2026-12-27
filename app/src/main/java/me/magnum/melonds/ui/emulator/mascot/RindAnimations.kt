package me.magnum.melonds.ui.emulator.mascot

import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.sin

/** What Rind does with nothing to react to; each lasts [length] seconds. */
internal enum class RindIdle(val length: Double) {
    FLOAT(12.8),
    CURIOUS(9.0),
    GROOVE(7.2),
    PROPELLER(7.0),
    PEEK(9.0),
    NAP(12.0),
}

/** Rind's poses as functions of time; `time` is seconds into an animation and `clock` never restarts, so the hover goes on through a change. */
internal class RindAnimations {
    /** How far the view's bottom edge is below his resting place, which is where he hides. */
    var bottomEdge = 555.0

    private val base = RindPose()
    private val before = RindPose()

    /** The idle loop: all animations in turn, each blended with the end of the one before. */
    fun setLoop(pose: RindPose, time: Double, clock: Double) {
        var timeLeft = time % LOOP_LENGTH
        var index = 0
        while (index < LOOP.lastIndex && timeLeft >= LOOP[index].length) {
            timeLeft -= LOOP[index].length
            index++
        }
        setIdle(pose, LOOP[index], timeLeft, clock)
        if (timeLeft < BLEND_LENGTH) {
            val previous = LOOP[(index + LOOP.size - 1) % LOOP.size]
            setIdle(before, previous, previous.length, clock)
            pose.setBlend(before, pose, ease(timeLeft / BLEND_LENGTH))
        }
    }

    fun setIdle(pose: RindPose, idle: RindIdle, time: Double, clock: Double) {
        when (idle) {
            RindIdle.FLOAT -> setFloat(pose, time, clock)
            RindIdle.CURIOUS -> setCurious(pose, time, clock)
            RindIdle.GROOVE -> setGroove(pose, time)
            RindIdle.PROPELLER -> setPropeller(pose, time, clock)
            RindIdle.PEEK -> setPeek(pose, time, clock)
            RindIdle.NAP -> setNap(pose, time, clock)
        }
    }

    fun setReaction(pose: RindPose, mood: RindMood, clock: Double) {
        when (mood) {
            RindMood.IDLE -> setFloat(pose, 0.0, clock)
            RindMood.PAUSED -> setPaused(pose)
            RindMood.SAVED -> setSaved(pose, clock)
            RindMood.FAST_FORWARD -> setFastForward(pose, clock)
            RindMood.TIRED -> {
                setTired(pose)
                pose.eyes = RindEyes.HALF
                pose.y = 40 + bob(clock) * 0.6
            }
        }
    }

    private fun setFloat(pose: RindPose, time: Double, clock: Double) {
        val lag = (bob(clock - 0.3) - bob(clock)) * 1.6
        val sway = 2 * wave(clock, 6.4, 0.9)
        pose.setRest()
        pose.y = bob(clock)
        pose.tilt = 1.4 * wave(clock, 6.4)
        pose.leftGap -= lag
        pose.rightGap -= lag
        pose.leftAngle += sway
        pose.rightAngle += sway
        pose.eyesOpen = blink(time, FLOAT_BLINKS)
    }

    private fun setCurious(pose: RindPose, time: Double, clock: Double) {
        setFloat(pose, 0.0, clock)
        val look = key(time, CURIOUS_LOOK)
        val lateLook = key(time - 0.13, CURIOUS_LOOK)
        val lateUp = key(time - 0.1, CURIOUS_UP)
        pose.x = 14 * look
        pose.tilt += 6 * look
        pose.eyesX = 38 * look
        pose.eyesY = -30 * key(time, CURIOUS_UP)
        pose.leftAngle += 9 * lateLook
        pose.rightAngle += 9 * lateLook
        pose.leftTurn -= 10 * lateLook
        pose.rightTurn -= 10 * lateLook
        pose.leftGap += 24 * lateUp
        pose.rightGap += 24 * lateUp
        pose.eyesOpen = blink(time, CURIOUS_BLINKS)
    }

    private fun setGroove(pose: RindPose, time: Double) {
        val length = RindIdle.GROOVE.length
        val beat = PI * time / 0.6
        val hop = abs(sin(beat))
        val landing = (1 - hop).pow(3)
        base.setRest()
        pose.setRest()
        pose.y = 8 - 34 * hop
        pose.tilt = 7 * sin(beat)
        pose.stretchX = 1 + 0.05 * landing
        pose.stretchY = 1 - 0.07 * landing
        pose.leftAngle += 7 * sin(beat - 0.7)
        pose.rightAngle += 7 * sin(beat - 0.7)
        pose.leftTurn += 13 * sin(beat - 1.2)
        pose.rightTurn += 13 * sin(beat - 1.2)
        pose.leftGap += 14 * landing
        pose.rightGap += 14 * landing
        pose.setBlend(base, pose, ease(time / 0.3) * ease((length - time) / 0.3))
        pose.eyes = if (time > 0.2 && time < 7) RindEyes.HAPPY else RindEyes.ROUND
        pose.eyesOpen = blink(time, GROOVE_BLINKS)
    }

    private fun setPropeller(pose: RindPose, time: Double, clock: Double) {
        val size = key(time, PROPELLER_SIZE)
        val squash = key(time, PROPELLER_SQUASH)
        val dizzy = key(time, PROPELLER_DIZZY)
        setFloat(base, 0.0, clock)
        pose.setRest()
        pose.y = key(time, PROPELLER_Y)
        pose.stretchX = size * (1 + 0.06 * squash)
        pose.stretchY = size * (1 - 0.09 * squash)
        pose.leftGap = key(time, PROPELLER_LEFT_GAP)
        pose.rightGap = key(time, PROPELLER_RIGHT_GAP)
        pose.eyesX = 20 * dizzy * cos(2 * PI * time / 0.8)
        pose.eyesY = 16 * dizzy * wave(time, 0.8)
        pose.tilt = 5 * dizzy * wave(time, 0.8)
        pose.setBlend(base, pose, key(time, PROPELLER_WEIGHT))
        // Three whole turns, so the ears are back where they were when it ends
        pose.earSpin = if (time < 4.3) key(time, PROPELLER_SPIN) else 0.0
        pose.eyes = if (time > 1.7 && time < 4.35) RindEyes.HAPPY else RindEyes.ROUND
        pose.eyesOpen = blink(time, PROPELLER_BLINKS)
    }

    private fun setPeek(pose: RindPose, time: Double, clock: Double) {
        setFloat(pose, 0.0, clock)
        val y = getPeekY(time)
        val lag = ((getPeekY(time - 0.07) - y) * 0.22).coerceIn(-70.0, 18.0)
        val wiggle = 9 * wave(time, 0.4) * key(time, PEEK_WIGGLE)
        val isAway = time > 0.7 && time < 7.8
        pose.y = if (isAway) y else y + pose.y
        pose.eyesX = 36 * key(time, PEEK_LOOK)
        pose.leftGap -= lag
        pose.rightGap -= lag
        pose.leftTurn += wiggle
        pose.rightTurn -= wiggle
        pose.eyesOpen = blink(time, PEEK_BLINKS)
    }

    /** He drops out of view, shows his ears, then his eyes, and hides again before he comes back. */
    private fun getPeekY(time: Double): Double {
        val hidden = bottomEdge + 505
        val earsOut = bottomEdge + 205
        val eyesOut = bottomEdge - 145
        return when {
            time < 0.95 -> ease(time, 0.7, 0.95, 0.0, -36.0)
            time < 2.2 -> ease(time, 0.95, 1.5, -36.0, hidden)
            time < 3.5 -> ease(time, 2.2, 2.7, hidden, earsOut)
            time < 6.1 -> ease(time, 3.5, 3.9, earsOut, eyesOut)
            time < 7.0 -> ease(time, 6.1, 6.35, eyesOut, hidden)
            time < 7.45 -> ease(time, 7.0, 7.45, hidden, -50.0)
            else -> ease(time, 7.45, 7.8, -50.0, 0.0)
        }
    }

    private fun setNap(pose: RindPose, time: Double, clock: Double) {
        val jolt = key(time, NAP_JOLT)
        val breath = wave(time, 3.4)
        setFloat(base, 0.0, clock)
        setTired(pose)
        pose.y = 44 + 7 * breath
        pose.tilt = 5.0
        pose.stretchX = 1 + 0.012 * breath
        pose.stretchY = 1 - 0.018 * breath
        pose.leftTurn += 3 * breath
        pose.rightTurn -= 3 * breath
        pose.setBlend(base, pose, key(time, NAP_WEIGHT))
        pose.eyes = RindEyes.ROUND
        pose.eyesOpen = min(key(time, NAP_EYES), blink(time, NAP_BLINKS))
        pose.y -= 46 * jolt
        pose.leftGap += 40 * jolt
        pose.rightGap += 40 * jolt
        pose.sleep = key(time, NAP_SLEEP)
    }

    private fun setTired(pose: RindPose) {
        pose.setRest()
        pose.setEars(leftAngle = -58.0, leftTurn = -100.0, rightAngle = 60.0, rightTurn = 100.0, gap = 70.0)
    }

    private fun setPaused(pose: RindPose) {
        pose.setRest()
        pose.setEars(leftAngle = -25.0, leftTurn = 25.0, rightAngle = 25.0, rightTurn = -25.0, gap = 30.0)
        pose.eyes = RindEyes.PAUSE
    }

    private fun setSaved(pose: RindPose, clock: Double) {
        pose.setRest()
        pose.setEars(leftAngle = -20.0, leftTurn = 6.0, rightAngle = 20.0, rightTurn = -4.0, gap = 56.0)
        pose.y = -20 + bob(clock)
        pose.eyes = RindEyes.HAPPY
    }

    private fun setFastForward(pose: RindPose, clock: Double) {
        pose.setRest()
        pose.setEars(
            leftAngle = -46.0,
            leftTurn = -20 + 4 * wave(clock, 0.27),
            rightAngle = 0.0,
            rightTurn = -44 + 4 * wave(clock, 0.23),
            gap = 34.0,
        )
        pose.x = 34.0
        pose.y = 3 * wave(clock, 0.2)
        pose.tilt = 4.0
        pose.eyes = RindEyes.FAST
    }

    private fun RindPose.setEars(leftAngle: Double, leftTurn: Double, rightAngle: Double, rightTurn: Double, gap: Double) {
        this.leftAngle = leftAngle
        this.leftTurn = leftTurn
        this.rightAngle = rightAngle
        this.rightTurn = rightTurn
        leftGap = gap
        rightGap = gap
    }

    companion object {
        const val BLEND_LENGTH = 0.4
        private const val SHUT_EYE_HEIGHT = 0.08
        private const val BLINK_HALF_LENGTH = 0.12

        val LOOP = arrayOf(
            RindIdle.FLOAT, RindIdle.CURIOUS, RindIdle.FLOAT, RindIdle.PROPELLER, RindIdle.FLOAT,
            RindIdle.PEEK, RindIdle.FLOAT, RindIdle.GROOVE, RindIdle.FLOAT, RindIdle.NAP,
        )
        val LOOP_LENGTH = LOOP.sumOf { it.length }

        // Times of blinks
        private val FLOAT_BLINKS = doubleArrayOf(2.1, 6.9, 7.25, 11.0)
        private val CURIOUS_BLINKS = doubleArrayOf(1.0, 3.22, 5.8, 7.3)
        private val GROOVE_BLINKS = doubleArrayOf(0.2, 7.0)
        private val PROPELLER_BLINKS = doubleArrayOf(1.7, 4.35, 6.1)
        private val PEEK_BLINKS = doubleArrayOf(4.1, 5.15, 8.1)
        private val NAP_BLINKS = doubleArrayOf(10.5, 10.85)

        // A time and its value, in pairs
        private val CURIOUS_LOOK = doubleArrayOf(0.8, 0.0, 1.2, -1.0, 3.0, -1.0, 3.45, 1.0, 5.6, 1.0, 6.0, 0.0)
        private val CURIOUS_UP = doubleArrayOf(6.3, 0.0, 6.7, 1.0, 7.9, 1.0, 8.4, 0.0)
        private val PROPELLER_WEIGHT = doubleArrayOf(0.8, 0.0, 1.1, 1.0, 5.6, 1.0, 6.2, 0.0)
        private val PROPELLER_SPIN = doubleArrayOf(1.6, 0.0, 4.3, 1080.0)
        private val PROPELLER_SIZE = doubleArrayOf(1.2, 1.0, 1.8, 0.88, 4.0, 0.88, 4.4, 1.0)
        private val PROPELLER_SQUASH = doubleArrayOf(0.8, 0.0, 1.3, 1.0, 1.7, 0.0, 4.35, 0.0, 4.5, 1.0, 4.85, 0.0)
        private val PROPELLER_DIZZY = doubleArrayOf(4.4, 0.0, 4.7, 1.0, 5.5, 1.0, 6.0, 0.0)
        private val PROPELLER_Y = doubleArrayOf(0.8, 0.0, 1.3, 22.0, 2.2, -60.0, 3.9, -60.0, 4.45, 14.0, 4.9, 0.0)
        private val PROPELLER_LEFT_GAP = doubleArrayOf(0.8, 34.0, 1.3, 14.0, 4.4, 14.0, 4.7, 62.0, 5.1, 34.0)
        private val PROPELLER_RIGHT_GAP = doubleArrayOf(0.8, 34.0, 1.3, 14.0, 4.4, 14.0, 4.75, 62.0, 5.2, 34.0)
        private val PEEK_LOOK = doubleArrayOf(4.2, 0.0, 4.45, -1.0, 5.0, -1.0, 5.3, 1.0, 5.8, 1.0, 6.0, 0.0)
        private val PEEK_WIGGLE = doubleArrayOf(2.7, 0.0, 2.85, 1.0, 3.3, 1.0, 3.5, 0.0)
        private val NAP_WEIGHT = doubleArrayOf(0.6, 0.0, 2.8, 1.0, 9.4, 1.0, 9.65, 0.0)
        private val NAP_JOLT = doubleArrayOf(9.4, 0.0, 9.6, 1.0, 10.2, 1.0, 10.7, 0.0)
        private val NAP_EYES = doubleArrayOf(0.6, 1.0, 1.2, 0.5, 1.5, 0.7, 2.6, 0.14, 9.4, 0.14, 9.55, 1.0)
        private val NAP_SLEEP = doubleArrayOf(3.0, 0.0, 3.4, 1.0, 9.2, 1.0, 9.4, 0.0)

        fun ease(progress: Double): Double {
            val clamped = progress.coerceIn(0.0, 1.0)
            return clamped * clamped * (3 - 2 * clamped)
        }

        private fun ease(time: Double, start: Double, end: Double, from: Double, to: Double): Double {
            return from + (to - from) * ease((time - start) / (end - start))
        }

        /** The value at [time], eased between the pairs in [keys] and held before the first and after the last. */
        private fun key(time: Double, keys: DoubleArray): Double {
            if (time <= keys[0]) {
                return keys[1]
            }
            for (i in 2 until keys.size step 2) {
                if (time < keys[i]) {
                    return ease(time, keys[i - 2], keys[i], keys[i - 1], keys[i + 1])
                }
            }
            return keys[keys.size - 1]
        }

        /** How far the eyes are open around a blink at [at]. */
        fun blink(time: Double, at: Double) = (abs(time - at) / BLINK_HALF_LENGTH).coerceIn(SHUT_EYE_HEIGHT, 1.0)

        private fun blink(time: Double, times: DoubleArray): Double {
            var open = 1.0
            for (at in times) {
                open = min(open, blink(time, at))
            }
            return open
        }

        private fun wave(time: Double, period: Double, delay: Double = 0.0) = sin(2 * PI * time / period - delay)

        private fun bob(clock: Double) = -9 * wave(clock, 3.2)
    }
}
