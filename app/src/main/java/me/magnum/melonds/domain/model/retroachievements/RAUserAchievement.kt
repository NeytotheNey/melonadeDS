package me.magnum.melonds.domain.model.retroachievements

import me.magnum.rcheevosapi.model.RAAchievement

data class RAUserAchievement(
    val achievement: RAAchievement,
    val isUnlocked: Boolean,
    val forHardcoreMode: Boolean,
) {

    /** The points this achievement is worth now, by its points, unlock state and hardcore or softcore mode. */
    fun userPointsWorth(): Int {
        return if (isUnlocked) {
            achievement.points
        } else {
            0
        }
    }
}