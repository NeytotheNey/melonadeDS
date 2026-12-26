package me.magnum.melonds.ui.emulator.mascot

import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

/** The box around what shows of Rind on black (head, side pucks and ears), in the drawing's units from his resting place. */
internal class RindOutline(private val pose: RindPose) {
    var left = Double.MAX_VALUE
        private set
    var top = Double.MAX_VALUE
        private set
    var right = -Double.MAX_VALUE
        private set
    var bottom = -Double.MAX_VALUE
        private set

    init {
        addCircle(0.0, 0.0, 165.0)
        for (x in listOf(-176.0, 176.0)) {
            addCircle(x, -18.0, 18.0)
            addCircle(x, 30.0, 18.0)
        }
        addEar(pose.leftAngle + pose.earSpin, pose.leftGap, pose.leftTurn)
        addEar(pose.rightAngle + pose.earSpin, pose.rightGap, pose.rightTurn)
    }

    private fun addEar(angle: Double, gap: Double, turn: Double) {
        for (y in listOf(-60.0, -176.0)) {
            val footX = rotatedX(0.0, y, turn)
            val footY = rotatedY(0.0, y, turn) - 199 - gap
            addCircle(rotatedX(footX, footY, angle), rotatedY(footX, footY, angle), 42.0)
        }
    }

    private fun addCircle(x: Double, y: Double, radius: Double) {
        val stretchedX = x * pose.stretchX
        val stretchedY = y * pose.stretchY
        val stretchedRadius = radius * max(pose.stretchX, pose.stretchY)
        val centerX = pose.x + rotatedX(stretchedX, stretchedY, pose.tilt)
        val centerY = pose.y + rotatedY(stretchedX, stretchedY, pose.tilt)
        left = min(left, centerX - stretchedRadius)
        top = min(top, centerY - stretchedRadius)
        right = max(right, centerX + stretchedRadius)
        bottom = max(bottom, centerY + stretchedRadius)
    }

    private fun rotatedX(x: Double, y: Double, degrees: Double) = x * cos(degrees * PI / 180) - y * sin(degrees * PI / 180)

    private fun rotatedY(x: Double, y: Double, degrees: Double) = x * sin(degrees * PI / 180) + y * cos(degrees * PI / 180)
}
