package me.magnum.rcheevosapi.model

/** [achievementAwarded] is false when the user had already unlocked the achievement. */
data class RAAwardAchievementResponse(
    val achievementAwarded: Boolean,
    val remainingAchievements: Int,
) {

    fun isSetMastered(): Boolean {
        return achievementAwarded && remainingAchievements == 0
    }
}