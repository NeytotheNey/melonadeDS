package me.magnum.melonds.ui.emulator.mascot

import me.magnum.melonds.ui.emulator.gbamascot.MascotCloseButton
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class RindPlacementTest {
    private class Screen(val width: Int, val height: Int, val density: Float)

    // A foldable's cover, that cover on its side, and the screens of two-screen handhelds
    private val screens = listOf(Screen(1248, 1972, 2.625f), Screen(1972, 1248, 2.625f), Screen(1280, 960, 2f), Screen(1080, 1920, 2.75f))

    private fun RindPlacement.fit(screen: Screen) = fit(screen.width, screen.height, 4 * screen.density)

    private fun assertInside(screen: Screen, placement: RindPlacement, animator: RindAnimator, name: String) {
        val outline = RindOutline(animator.pose)
        val x = placement.getX(animator.clock)
        val y = placement.getY(animator.clock)
        val where = "$name on ${screen.width}x${screen.height}"
        assertTrue("$where, left ${outline.left}", x + outline.left * placement.scale >= 0)
        assertTrue("$where, right ${outline.right}", x + outline.right * placement.scale <= screen.width)
        assertTrue("$where, top ${outline.top}", y + outline.top * placement.scale >= 0)
    }

    @Test
    fun heIsNeverCutOffAtTheSidesOrTheTopWhileHeIdles() {
        for (screen in screens) {
            val placement = RindPlacement().apply { fit(screen) }
            val animator = RindAnimator().apply { animations.bottomEdge = placement.bottomEdge }
            repeat(4 * 109 * 30) {
                animator.advance(1 / 30.0)
                assertInside(screen, placement, animator, "${animator.clock} s")
            }
        }
    }

    @Test
    fun heIsNeverCutOffAtTheSidesOrTheTopInAMoodChange() {
        val screen = screens.first()
        val placement = RindPlacement().apply { fit(screen) }
        for (first in RindMood.entries) {
            for (second in RindMood.entries) {
                // All moments of the idle loop when that's where the change starts
                for (step in 0 until if (first == RindMood.IDLE) 1090 else 40) {
                    val animator = RindAnimator().apply { animations.bottomEdge = placement.bottomEdge }
                    animator.setMood(first)
                    animator.advance(0.5)
                    animator.advance(step / 10.0)
                    animator.setMood(second)
                    repeat(15) {
                        animator.advance(1 / 30.0)
                        assertInside(screen, placement, animator, "$first to $second after ${step / 10.0} s")
                    }
                }
            }
        }
    }

    @Test
    fun hePeeksOverTheBottomEdgeOfAnyScreen() {
        for (screen in screens) {
            val placement = RindPlacement().apply { fit(screen) }
            val animations = RindAnimations().apply { bottomEdge = placement.bottomEdge }
            val pose = RindPose()

            animations.setIdle(pose, RindIdle.PEEK, 1.8, 0.0)
            assertTrue("Hidden", RindOutline(pose).top > placement.bottomEdge)
            animations.setIdle(pose, RindIdle.PEEK, 3.1, 0.0)
            assertTrue("Only his ears out", RindOutline(pose).top < placement.bottomEdge && pose.y - 165 > placement.bottomEdge)
            animations.setIdle(pose, RindIdle.PEEK, 4.6, 0.0)
            assertTrue("His eyes out", pose.y + 15 + 48 < placement.bottomEdge && pose.y + 165 > placement.bottomEdge)
        }
    }

    @Test
    fun theDriftStaysWithinItsLimit() {
        val placement = RindPlacement().apply { fit(1000, 1600, 10f) }
        val x = (0..5000).map { placement.getX(it / 10.0) }
        val y = (0..5000).map { placement.getY(it / 10.0) }

        assertEquals(490f, x.min(), 0.1f)
        assertEquals(510f, x.max(), 0.1f)
        assertEquals(20f, y.max() - y.min(), 0.1f)
    }

    @Test
    fun theTopCornersAreClearForTheCloseButtonOnTwoScreenHandhelds() {
        // The Retroid Pocket Duo's screens
        for (screen in listOf(Screen(1280, 960, 2.30625f), Screen(1080, 1920, 2.30625f))) {
            val placement = RindPlacement().apply { fit(screen) }
            val buttonSize = MascotCloseButton.SIZE_DP * screen.density
            val drift = 4 * screen.density
            val besideHim = screen.width / 2f - drift - RindPlacement.HALF_WIDTH * placement.scale
            val aboveHim = screen.height - (placement.bottomEdge * placement.scale).toFloat() - drift - RindPlacement.ABOVE_CENTER * placement.scale
            assertTrue("${screen.width}x${screen.height}: $besideHim beside, $aboveHim above", besideHim >= buttonSize || aboveHim >= buttonSize)
        }
    }

    @Test
    fun aViewWithNoSizeYetHasFiniteNumbers() {
        val placement = RindPlacement().apply { fit(0, 0, 10f) }

        assertTrue(placement.bottomEdge.isFinite() && placement.scale > 0)
    }
}
