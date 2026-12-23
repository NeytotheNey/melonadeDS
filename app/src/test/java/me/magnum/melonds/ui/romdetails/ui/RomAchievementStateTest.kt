package me.magnum.melonds.ui.romdetails.ui

import me.magnum.melonds.domain.model.retroachievements.RARuntimeUserAchievement
import me.magnum.melonds.domain.model.retroachievements.RAUserAchievement
import me.magnum.melonds.ui.common.achievements.ui.model.AchievementUiModel
import me.magnum.melonds.ui.romdetails.ui.preview.mockRAAchievementPreview
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class RomAchievementStateTest {

    private fun userAchievement(isUnlocked: Boolean) = RAUserAchievement(mockRAAchievementPreview(), isUnlocked, forHardcoreMode = false)

    private fun runtimeModel(isUnlocked: Boolean) = AchievementUiModel.RuntimeAchievementUiModel(RARuntimeUserAchievement(userAchievement(isUnlocked), progress = 0, target = 0))

    @Test
    fun anAchievementWaitingToBeSentIsNeitherLockedNorUnlocked() {
        assertNull(runtimeModel(isUnlocked = false).isUnlocked(isPending = true))
        assertNull(runtimeModel(isUnlocked = true).isUnlocked(isPending = true))
    }

    @Test
    fun otherAchievementsHaveTheirState() {
        for (isUnlocked in listOf(true, false)) {
            assertEquals(isUnlocked, runtimeModel(isUnlocked).isUnlocked(isPending = false))
            assertEquals(isUnlocked, AchievementUiModel.UserAchievementUiModel(userAchievement(isUnlocked)).isUnlocked(isPending = false))
        }
        assertNull(AchievementUiModel.PrimedAchievementUiModel(mockRAAchievementPreview()).isUnlocked(isPending = false))
    }
}
