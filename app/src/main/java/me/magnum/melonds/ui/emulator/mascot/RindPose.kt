package me.magnum.melonds.ui.emulator.mascot

internal enum class RindEyes { ROUND, PAUSE, FAST, HAPPY, HALF }

/** Where Rind's parts are at one moment, in the drawing's units and degrees; objects are reused, so a frame makes none. */
internal class RindPose {
    var x = 0.0
    var y = 0.0
    var tilt = 0.0
    var stretchX = 1.0
    var stretchY = 1.0

    var eyes = RindEyes.ROUND
    var eyesX = 0.0
    var eyesY = 0.0
    /** 1 is open, 0 is shut. */
    var eyesOpen = 1.0

    // An ear floats at an angle around the head, a gap away from it, and is turned about its own foot
    var leftAngle = 0.0
    var leftTurn = 0.0
    var leftGap = 0.0
    var rightAngle = 0.0
    var rightTurn = 0.0
    var rightGap = 0.0
    /** Added to both ears' angles, for the propeller. */
    var earSpin = 0.0

    /** How visible the Zs over a sleeping Rind are, from 0 to 1. */
    var sleep = 0.0

    init {
        setRest()
    }

    fun setRest() {
        x = 0.0
        y = 0.0
        tilt = 0.0
        stretchX = 1.0
        stretchY = 1.0
        eyes = RindEyes.ROUND
        eyesX = 0.0
        eyesY = 0.0
        eyesOpen = 1.0
        leftAngle = REST_LEFT_ANGLE
        leftTurn = REST_LEFT_TURN
        leftGap = REST_GAP
        rightAngle = REST_RIGHT_ANGLE
        rightTurn = REST_RIGHT_TURN
        rightGap = REST_GAP
        earSpin = 0.0
        sleep = 0.0
    }

    fun set(other: RindPose) = setBlend(other, other, 1.0)

    /** The pose between [from] and [to] at [weight], from 0 to 1; either may be this pose. */
    fun setBlend(from: RindPose, to: RindPose, weight: Double) {
        x = blend(from.x, to.x, weight)
        y = blend(from.y, to.y, weight)
        tilt = blend(from.tilt, to.tilt, weight)
        stretchX = blend(from.stretchX, to.stretchX, weight)
        stretchY = blend(from.stretchY, to.stretchY, weight)
        eyes = if (weight < 0.5) from.eyes else to.eyes
        eyesX = blend(from.eyesX, to.eyesX, weight)
        eyesY = blend(from.eyesY, to.eyesY, weight)
        eyesOpen = blend(from.eyesOpen, to.eyesOpen, weight)
        leftAngle = blend(from.leftAngle, to.leftAngle, weight)
        leftTurn = blend(from.leftTurn, to.leftTurn, weight)
        leftGap = blend(from.leftGap, to.leftGap, weight)
        rightAngle = blend(from.rightAngle, to.rightAngle, weight)
        rightTurn = blend(from.rightTurn, to.rightTurn, weight)
        rightGap = blend(from.rightGap, to.rightGap, weight)
        earSpin = blend(from.earSpin, to.earSpin, weight)
        sleep = blend(from.sleep, to.sleep, weight)
    }

    private fun blend(from: Double, to: Double, weight: Double) = from + (to - from) * weight

    companion object {
        const val REST_LEFT_ANGLE = -24.0
        const val REST_LEFT_TURN = 8.0
        const val REST_RIGHT_ANGLE = 25.0
        const val REST_RIGHT_TURN = 3.0
        const val REST_GAP = 34.0
    }
}
