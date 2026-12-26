package me.magnum.melonds.ui.emulator.mascot

import kotlin.math.min
import kotlin.math.round

/** Moves [pose] through the idle loop and the moods; its clock stands still between calls of [advance]. */
internal class RindAnimator {
    val pose = RindPose()
    val animations = RindAnimations()
    var clock = 0.0
        private set
    /** Whether [advance] would leave the pose as it is, until the next mood. */
    val isStill: Boolean
        get() = mood == RindMood.PAUSED && !isChangingMood

    private val poseBeforeMood = RindPose()
    private var mood = RindMood.IDLE
    private var moodStartClock = 0.0
    private var isChangingMood = false

    init {
        advance(0.0)
    }

    fun setMood(newMood: RindMood) {
        if (newMood == mood) {
            return
        }
        poseBeforeMood.set(pose)
        // The short way back, not all the turns the propeller made
        poseBeforeMood.earSpin -= 360 * round(poseBeforeMood.earSpin / 360)
        mood = newMood
        moodStartClock = clock
        isChangingMood = true
    }

    fun advance(seconds: Double) {
        clock += seconds
        val moodTime = clock - moodStartClock
        if (mood == RindMood.IDLE) {
            // From its start, since he could have been hidden or asleep when the last mood came
            animations.setLoop(pose, moodTime, clock)
        } else {
            animations.setReaction(pose, mood, clock)
        }

        isChangingMood = isChangingMood && moodTime < RindAnimations.BLEND_LENGTH
        if (isChangingMood) {
            pose.setBlend(poseBeforeMood, pose, RindAnimations.ease(moodTime / RindAnimations.BLEND_LENGTH))
            // The eyes change their shape halfway, while they're shut
            pose.eyesOpen = min(pose.eyesOpen, RindAnimations.blink(moodTime, RindAnimations.BLEND_LENGTH / 2))
        }
    }
}
