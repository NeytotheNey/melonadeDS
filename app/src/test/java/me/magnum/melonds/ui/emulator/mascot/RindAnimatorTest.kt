package me.magnum.melonds.ui.emulator.mascot

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

class RindAnimatorTest {
    private val animations = RindAnimations()
    private val pose = RindPose()

    private fun RindPose.values() = listOf(
        x, y, tilt, stretchX, stretchY, eyesX, eyesY, eyesOpen, leftAngle, leftTurn, leftGap, rightAngle, rightTurn, rightGap, earSpin, sleep,
    )

    private fun assertFinite(pose: RindPose, name: String) {
        assertTrue("$name: ${pose.values()}", pose.values().all { it.isFinite() })
        assertTrue(name, pose.eyesOpen in 0.079..1.0)
        assertTrue(name, pose.sleep in 0.0..1.0)
    }

    private fun assertClose(expected: RindPose, actual: RindPose, tolerance: Double, name: String) {
        assertEquals(name, expected.eyes, actual.eyes)
        expected.values().zip(actual.values()).forEachIndexed { i, (a, b) -> assertTrue("$name, value $i: $a and $b", abs(a - b) <= tolerance) }
    }

    @Test
    fun everyAnimationHasFinitePoses() {
        for (idle in RindIdle.entries) {
            for (frame in 0..(idle.length * 30).toInt()) {
                animations.setIdle(pose, idle, frame / 30.0, 1000 + frame / 30.0)
                assertFinite(pose, "$idle at frame $frame")
            }
        }
        for (mood in RindMood.entries) {
            for (frame in 0..300) {
                animations.setReaction(pose, mood, frame / 30.0)
                assertFinite(pose, "$mood at frame $frame")
            }
        }
    }

    // Within a few units of the hover, which the blend of the loop then hides
    @Test
    fun everyAnimationStartsAndEndsInTheHover() {
        val hover = RindPose()
        for (idle in RindIdle.entries) {
            for (clock in listOf(0.0, 0.8, 1.7, 2.4, 5.1)) {
                animations.setReaction(hover, RindMood.IDLE, clock)
                animations.setIdle(pose, idle, 0.0, clock)
                assertClose(hover, pose, 10.0, "Start of $idle")
                animations.setIdle(pose, idle, idle.length, clock)
                assertClose(hover, pose, 10.0, "End of $idle")
            }
        }
    }

    @Test
    fun theLoopHasNoJumpFromOneAnimationToTheNext() {
        val before = RindPose()
        var start = 0.0
        for (idle in RindAnimations.LOOP) {
            start += idle.length
            animations.setLoop(before, start - 0.001, start)
            animations.setLoop(pose, start + 0.001, start)
            assertClose(before, pose, 0.1, "After $idle")
        }
        assertEquals(RindAnimations.LOOP_LENGTH, start, 0.001)
        animations.setLoop(pose, start * 50 - 1e-9, start)
        assertFinite(pose, "End of the loop")
    }

    @Test
    fun aMoodChangeStartsFromTheLastPoseAndHidesTheNewEyes() {
        for (startTime in listOf(3.0, 17.0, 36.8, 60.0, 90.0, 104.0)) {
            val animator = RindAnimator()
            animator.advance(startTime)
            val before = RindPose().apply { set(animator.pose) }
            before.earSpin -= 360 * Math.round(before.earSpin / 360)

            animator.setMood(RindMood.PAUSED)
            animator.advance(0.0)
            assertClose(before, animator.pose, 0.001, "Mood change at $startTime")
            assertEquals(before.eyes, animator.pose.eyes)
            animator.advance(0.2)
            assertEquals(0.08, animator.pose.eyesOpen, 0.08)
        }
    }

    @Test
    fun onlyThePausedPoseIsStillOnceItIsReached() {
        val animator = RindAnimator()
        assertFalse(animator.isStill)

        animator.setMood(RindMood.PAUSED)
        animator.advance(0.3)
        assertFalse(animator.isStill)
        animator.advance(0.2)
        assertTrue(animator.isStill)
        val still = RindPose().apply { set(animator.pose) }
        animator.advance(5.0)
        assertClose(still, animator.pose, 0.0, "Paused pose")

        for (mood in listOf(RindMood.SAVED, RindMood.FAST_FORWARD, RindMood.TIRED, RindMood.IDLE)) {
            animator.setMood(mood)
            animator.advance(1.0)
            assertFalse("$mood", animator.isStill)
        }
    }

    @Test
    fun afterAMoodTheLoopStartsAgainInsteadOfHiddenOrAsleep() {
        val animator = RindAnimator()
        // Hidden in the middle of the peek
        animator.advance(12.8 * 3 + 9 + 7 + 2)
        assertTrue(animator.pose.y > 1000)

        animator.setMood(RindMood.PAUSED)
        animator.advance(1.0)
        animator.setMood(RindMood.IDLE)
        animator.advance(1.0)

        assertTrue("${animator.pose.y}", abs(animator.pose.y) < 10)
    }
}
