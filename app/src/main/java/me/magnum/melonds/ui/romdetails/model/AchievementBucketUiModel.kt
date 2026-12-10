package me.magnum.melonds.ui.romdetails.model

import me.magnum.melonds.ui.common.achievements.ui.model.AchievementUiModel

data class AchievementBucketUiModel(
    val bucket: Bucket,
    val achievements: List<AchievementUiModel>,
) {

    /** The buckets achievements are sorted into, in their preferred display order. */
    enum class Bucket(val displayOrder: Int) {
        PendingSubmissions(0),
        ActiveChallenges(1),
        RecentlyUnlocked(2),
        AlmostThere(3),
        Locked(4),
        Unlocked(5),
    }
}